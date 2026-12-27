"""Compare the same local workload in isolated Windows browser processes."""
import argparse
from contextlib import contextmanager, ExitStack
from dataclasses import dataclass
import errno
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import math
import os
from pathlib import Path
import platform
import secrets
import selectors
from socketserver import TCPServer
import shutil
import statistics
import threading
import time
import uuid

from windows import Browser, before_trial, blood_build, executable, version

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / ".scratch" / "bench-work"
PAGE = Path(__file__).with_name("page.html").read_bytes()
CLOCK = time.perf_counter


def decode_signal(path, key, count):
    parts = path.split("/")
    if len(parts) != 4 or parts[:2] != ["", key] or not parts[2].isdecimal():
        return None
    tab = int(parts[2])
    if tab >= count or parts[3] not in ("ready", "frame"):
        return None
    return tab, parts[3]


def validate_cycle(sequence, count):
    if (len(sequence) != count + 1 or set(sequence) != set(range(count))
            or sequence[-1] != sequence[0]):
        raise ValueError(f"Expected one full cycle of {count} tabs, saw {sequence}")


class Loopback(ThreadingHTTPServer):
    allow_reuse_address = False

    def __init__(self, host):
        # A customized Windows ephemeral range may include ports blocked by
        # Fetch (for example 10080). Bind directly, without a check/use race.
        for attempt in range(32):
            try:
                super().__init__((host, 49152 + secrets.randbelow(16384)), Handler)
                return
            except OSError as error:
                if attempt == 31 or error.errno not in (errno.EADDRINUSE, errno.EACCES, 10048, 10013):
                    raise

    # HTTPServer.server_bind does a reverse name lookup. Keep every request
    # local, even on hosts without PTR entries for additional loopback IPs.
    def server_bind(self):
        TCPServer.server_bind(self)
        self.server_name, self.server_port = self.server_address[:2]


class Fixture(Loopback):
    """Keep the same loopback address and page identities through a restart."""
    request_queue_size = 256

    def __init__(self, count):
        self.lock = threading.Condition()
        self.key = uuid.uuid4().hex
        self.pages = {f"/{self.key}/{i}": PAGE.replace(b"@TAB@", str(i).encode()) for i in range(count)}
        self.documents = {path: i for i, path in enumerate(self.pages)}
        self._requests = []
        self.frames = []
        self.sizes = {}
        self.target = None
        self.rejected_frames = 0
        self.ready = {}
        super().__init__("127.0.0.1")
        self.urls = [f"http://127.0.0.1:{self.server_port}{path}" for path in self.pages]

    @property
    def requests(self):
        with self.lock:
            return tuple(self._requests)

    def record_get(self, path):
        tab = self.documents.get(path.partition("?")[0])
        if tab is not None:
            with self.lock:
                self._requests.append(tab)

    def signal(self, path):
        t = CLOCK()
        path, _, dimensions = path.partition("?")
        signal = decode_signal(path, self.key, len(self.pages))
        if signal is None:
            return
        tab, event = signal
        with self.lock:
            if event == "frame":
                w, h, scale = dimensions.split(",")
                size = (int(w), int(h), float(scale))
                self.sizes[tab] = size
                if self.target and (size[2] != self.target[2] or
                                    any(abs(size[i] - self.target[i]) > 2 for i in (0, 1))):
                    self.rejected_frames += 1
                else:
                    # Store the time of the matching frame, not an earlier
                    # signal sent before the browser finished resizing.
                    self.frames.append((tab, t))
            else:
                self.ready.setdefault(tab, t)
            self.lock.notify_all()

    def reset(self):
        with self.lock:
            self._requests.clear()
            self.frames.clear()
            self.sizes.clear()
            self.rejected_frames = 0
            self.ready.clear()

    def wait_frame(self, since, previous=None):
        with self.lock:
            def get():
                return next(((i, t) for i, t in self.frames if t >= since and i != previous), None)
            result = self.lock.wait_for(get, timeout=20 if previous is None else 5)
            if not result:
                raise TimeoutError(f"No matching visible frame after tab {previous}. "
                                   f"Loaded {len(self.ready)} pages, target {self.target}, sizes {self.sizes}.")
            return result

    def checked_viewport(self, tab):
        with self.lock:
            width, height, scale = self.sizes[tab]
            w, h, ratio = self.target
            if abs(width - w) > 2 or abs(height - h) > 2 or ratio != scale:
                raise ValueError(f"Viewport changed during run: {width}x{height} @{scale}.")
            return width, height, scale

    def wait_all(self):
        with self.lock:
            if not self.lock.wait_for(lambda: len(self.ready) == len(self.pages), timeout=30):
                raise TimeoutError(f"Only {len(self.ready)} of {len(self.pages)} pages initialized.")
            return max(self.ready.values())


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    disable_nagle_algorithm = True
    document_cache = "no-store"

    def handle(self):
        try:
            super().handle()
        except (ConnectionResetError, ConnectionAbortedError, BrokenPipeError):
            pass  # Browser shutdown can reset an idle HTTP keep-alive connection.

    def do_GET(self):
        self.server.record_get(self.path)
        page = self.server.pages.get(self.path)
        if page is None:
            self.server.signal(self.path)
            self.send_response(204)
        else:
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(page)))
        self.send_header("Cache-Control", self.document_cache if page is not None else "no-store")
        self.end_headers()
        if page is not None:
            self.wfile.write(page)

    def log_message(self, *args):
        pass


@contextmanager
def workload(count, sites=1, *, handler=Handler):
    if not 1 <= sites <= count <= 100:
        raise ValueError("Expected one to 100 loopback addresses, at most one per tab.")
    if not WORK.resolve().is_relative_to(ROOT):
        raise RuntimeError("Expected a project-local scratch directory.")
    WORK.mkdir(exist_ok=True, parents=True)
    folder = WORK / ("run-" + uuid.uuid4().hex)
    folder.mkdir()
    try:
        with ExitStack() as stack:
            fixture = stack.enter_context(Fixture(count))
            listeners = [fixture]
            for i in range(2, sites+1):
                extra = stack.enter_context(Loopback(f"127.0.0.{i}"))
                extra.pages = fixture.pages
                extra.signal = fixture.signal
                extra.record_get = fixture.record_get
                listeners.append(extra)
            fixture.urls = [
                f"http://{server.server_address[0]}:{server.server_port}{path}"
                for i, path in enumerate(fixture.pages)
                for server in [listeners[i % sites]]
            ]
            selector = stack.enter_context(selectors.DefaultSelector())
            stop = threading.Event()
            for server in listeners:
                server.RequestHandlerClass = handler
                server.timeout = 0
                selector.register(server, selectors.EVENT_READ)

            def service():
                while not stop.is_set():
                    for key, _ in selector.select(.05):
                        key.fileobj.handle_request()

            thread = threading.Thread(target=service, daemon=True)
            thread.start()
            try:
                yield folder, fixture
            finally:
                stop.set()
                thread.join()
    finally:
        # Only this trial's random profile, never the installed browser's profile.
        if folder.resolve().parent == WORK.resolve() and not folder.is_junction():
            for attempt in range(5):
                try:
                    shutil.rmtree(folder)
                    break
                except OSError:
                    if attempt == 4:
                        print("Locked benchmark files remain in", folder.name)
                    else:
                        time.sleep(0.3)


def cycle(app, fixture, first):
    tabs = [first]
    times = []
    for _ in fixture.urls:
        time.sleep(0.12)
        sent = CLOCK()
        app.next_tab()
        tab, stamp = fixture.wait_frame(sent, tabs[-1])
        times.append(round(1000 * (stamp - sent), 2))
        tabs.append(tab)
    validate_cycle(tabs, len(fixture.urls))
    return times


def calibrate(browser, viewport):
    """Match CSS content dimensions, including the space used by browser controls."""
    bounds = (1280, 800)
    for _ in range(3):
        with workload(1) as (folder, fixture):
            with Browser(browser, folder, fixture.urls, bounds) as app:
                first, _ = fixture.wait_frame(app.start)
                time.sleep(.3)  # Untimed calibration lets native toolbars settle.
                app.find_window()
                width, height, ratio = fixture.sizes[first]
                app.close()
        if abs(width - viewport[0]) <= 2 and abs(height - viewport[1]) <= 2:
            return bounds, ratio
        # Win32 uses physical pixels. The Chrome/Edge CLI accepts logical units.
        unit = ratio if browser == "Blood" else 1
        bounds = tuple(round(old + (goal - got) * unit)
                       for old, goal, got in zip(bounds, viewport, [width, height]))
    raise ValueError(f"Cannot match {browser} viewport. Choose a smaller --viewport WIDTH HEIGHT.")


@dataclass(frozen=True)
class TrialWindow:
    bounds: tuple[int, int]
    viewport: tuple[int, int]
    ratio: float

    def launch(self, browser, folder, fixture, restore=False):
        fixture.reset()
        fixture.target = (*self.viewport, self.ratio)
        return Browser(browser, folder, [] if restore else fixture.urls, self.bounds)


def measure(browser, folder, fixture, restore, settle, seconds, display):
    count = len(fixture.urls)
    with display.launch(browser, folder, fixture, restore) as app:
        first, timestamp = fixture.wait_frame(app.start)
        if not restore:
            fixture.wait_all()
        time.sleep(settle)
        cpu_start, start = app.cpu(), CLOCK()
        time.sleep(seconds)
        cpu_percent = 100 * (app.cpu() - cpu_start) / ((CLOCK() - start) * os.cpu_count())
        memory = app.memory()
        with fixture.lock:
            loaded = fixture.ready.copy()
            visible = set(fixture.sizes)
        result = {
            "browser": browser, "tabs": count, "restore": restore,
            "first_visible_ms": round(1000 * (timestamp - app.start), 2),
            "idle_cpu_machine_pct": round(cpu_percent, 3),
            "loaded_at_sample": len(loaded), "first_tab": first, **memory,
        }
        result["window_px"] = app.find_window()
        width, height, scale = fixture.checked_viewport(first)
        result["viewport_css"] = [width, height]
        result["device_pixel_ratio"] = scale
        if len(loaded) == count:
            result["all_initialized_ms"] = round(1000 * (max(loaded.values()) - app.start), 2)
        if count > 1:
            if visible != {first}:
                raise ValueError(f"Expected a single visible tab before switching, got {fixture.frames}")
            # The first pass may load deferred tabs. Repeat the same cycle only
            # after every document has initialized, preserving both time series.
            for key in ("switch", "repeat_switch"):
                elapsed = cycle(app, fixture, first)
                fixture.wait_all()
                result[f"{key}_ms"] = elapsed
                result[f"{key}_median_ms"] = round(statistics.median(elapsed), 2)
                result[f"{key}_p95_ms"] = sorted(elapsed)[math.ceil(len(elapsed) * 0.95) - 1]
        result["rejected_frames"] = fixture.rejected_frames
        app.close()
        return result


def measure_launch_switch(browser, folder, fixture, display):
    """Isolate input during startup from the two settled cycles and session restore."""
    with display.launch(browser, folder, fixture) as app:
        first, stamp = fixture.wait_frame(app.start)
        width, height, scale = fixture.checked_viewport(first)
        minimum = (int(width * scale), int(height * scale))
        window = app.find_window(minimum_client=minimum)
        time.sleep(max(0, stamp + .12 - CLOCK()))
        with fixture.lock:
            if set(fixture.sizes) != {first}:
                raise ValueError("Multiple documents visible before the launch switch.")
            width, height, scale = fixture.checked_viewport(first)
            loaded = len(fixture.ready)
        sent = CLOCK()
        app.next_tab()
        second, shown = fixture.wait_frame(sent, previous=first)
        finished = fixture.wait_all()
        fixture.checked_viewport(second)
        with fixture.lock:
            if set(fixture.sizes) != {first, second}:
                raise ValueError("Unexpected visible document during the launch switch.")
        app.close()
        return {
            "browser": browser, "tabs": len(fixture.urls), "restore": False,
            "window_px": window, "viewport_css": [width, height], "device_pixel_ratio": scale,
            "first_tab": first, "second_tab": second, "loaded_at_sample": loaded,
            "first_visible_ms": round(1000 * (stamp - app.start), 2),
            "input_after_first_ms": round(1000 * (sent - stamp), 2),
            "launch_switch_ms": round(1000 * (shown - sent), 2),
            "second_visible_ms": round(1000 * (shown - app.start), 2),
            "all_initialized_ms": round(1000 * (finished - app.start), 2),
            "rejected_frames": fixture.rejected_frames,
        }


def summarize(runs):
    groups = {}
    for sample in runs:
        key = (sample["browser"], sample["tabs"], sample["restore"])
        groups.setdefault(key, []).append(sample)
    rows = []
    for (name, tabs, restore), samples in groups.items():
        row = {"browser": name, "tabs": tabs, "restore": restore, "samples": len(samples)}
        loaded = [sample["loaded_at_sample"] for sample in samples]
        row["loaded_range"] = [min(loaded), max(loaded)]
        for field in ("first_visible_ms", "all_initialized_ms", "loaded_at_sample", "private_mib",
                      "private_ws_mib", "working_set_mib", "idle_cpu_machine_pct",
                      "switch_median_ms", "switch_p95_ms", "repeat_switch_median_ms", "repeat_switch_p95_ms",
                      "launch_switch_ms", "second_visible_ms", "input_after_first_ms"):
            if all(field in sample for sample in samples):
                row[field] = round(statistics.median(sample[field] for sample in samples), 3)
        rows.append(row)
    return rows


def main():
    import ctypes
    ctypes.windll.user32.SetThreadDpiAwarenessContext(ctypes.c_void_p(-4))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--viewport", nargs=2, type=int, default=[1040, 612])
    parser.add_argument("--browsers", nargs="+", choices=("Blood", "Chrome", "Edge"),
                        default=["Blood", "Chrome", "Edge"])
    parser.add_argument("--trials", type=int, default=3)
    parser.add_argument("--tabs", type=int, default=20)
    parser.add_argument("--sites", type=int, default=1,
                        help="Distinct loopback IPs in the multi-tab workload (default: one site).")
    parser.add_argument("--skip-single", action="store_true")
    parser.add_argument("--launch-switch", action="store_true",
                        help="Fresh multi-tab launch only. Switch 120 ms after the first visible page.")
    parser.add_argument("--settle", type=float, default=4)
    parser.add_argument("--seconds", type=float, default=5)
    args = parser.parse_args()
    if not 1 <= args.sites <= args.tabs:
        parser.error("--sites must be between 1 and --tabs.")
    if args.trials < 1 or not 2 <= args.tabs <= 100 or args.settle < 0 or args.seconds < 0.25:
        parser.error("Use at least 1 trial, 2-100 tabs, nonnegative settling time, and >=0.25 CPU seconds.")
    if not WORK.resolve().is_relative_to(ROOT):
        raise RuntimeError("Benchmarks need a project-local .scratch folder.")
    temp = WORK / "tmp"
    temp.mkdir(parents=True, exist_ok=True)
    os.environ.update({key: str(temp) for key in ("TEMP", "TMP", "TMPDIR")})
    output = WORK / (time.strftime("results-%Y%m%d-%H%M%S") + ".json")
    runs = []
    data = {
        "settings": vars(args), "windows": platform.version(), "logical_cpus": os.cpu_count(),
        "fixture_sha256": hashlib.sha256(PAGE).hexdigest(),
        "builds": {name: version(executable(name)) for name in args.browsers}, "runs": runs,
    }
    if "Blood" in args.browsers:
        data.update(blood_build())
    print(output.relative_to(ROOT), flush=True)
    calibration = {name: calibrate(name, args.viewport) for name in args.browsers}
    if len({scale for _, scale in calibration.values()}) != 1:
        raise ValueError("Browser device pixel ratios differ.")
    data["calibration"] = calibration
    print("Calibration", calibration, flush=True)
    for i in range(args.trials):
        offset = i % len(args.browsers)
        for name in args.browsers[offset:] + args.browsers[:offset]:
            size, ratio = calibration[name]
            display = TrialWindow(size, tuple(args.viewport), ratio)
            for n in ([args.tabs] if args.skip_single or args.launch_switch else [1, args.tabs]):
                with workload(n, min(n, args.sites)) as (folder, fixture):
                    for restore in ([False] if args.launch_switch else [False, True]):
                        load = before_trial()
                        if args.launch_switch:
                            sample = measure_launch_switch(name, folder, fixture, display)
                        else:
                            sample = measure(name, folder, fixture, restore, args.settle, args.seconds, display)
                        sample.update(load)
                        sample["trial"] = i + 1
                        runs.append(sample)
                        print({k: v for k, v in sample.items() if k not in ("switch_ms", "repeat_switch_ms")},
                              flush=True)
                        data["medians"] = summarize(runs)
                        data["complete"] = False
                        output.write_text(json.dumps(data, indent=2), encoding="utf-8")
    data["complete"] = True
    output.write_text(json.dumps(data, indent=2), encoding="utf-8")
    print("Medians", json.dumps(data["medians"], indent=2))


if __name__ == "__main__":
    main()
