"""Time twelve article visits and returns in one live tab on two loopback sites."""
import argparse
import ctypes
import hashlib
import json
from pathlib import Path
import platform
from statistics import median
import threading
import time
from urllib.parse import urlsplit

from compare import Browser, CLOCK, Handler, ROOT, WORK, calibrate, workload
from windows import before_trial, blood_build, executable, version

PAGE = Path(__file__).with_name("reading.html").read_bytes()
VIEWPORT = (1040, 612)
FIELDS = ("open_cross_ms", "back_cross_ms", "open_same_ms", "back_same_ms")


class Reading:
    """Require a return to the list after each new article. Exclude reading time."""

    def __init__(self, urls, viewport, ratio):
        self.urls = urls
        self.viewport = viewport
        self.ratio = ratio
        self.order = [0] + [page for article in range(1, len(urls)) for page in (article, 0)]
        self.index = -1
        self.started = None
        self.durations = {key: [] for key in FIELDS}
        self.restored = []

    def depart(self, page, now):
        if (self.index < 0 or self.index + 1 >= len(self.order) or self.started is not None
                or page != self.order[self.index]):
            raise ValueError("Unexpected navigation start")
        self.started = now

    def arrive(self, page, view, now):
        i = self.index + 1
        if i >= len(self.order) or self.order[i] != page:
            raise ValueError("Unexpected page or navigation order")
        width, height, scale, hidden, cached = view.split(",")
        if (hidden != "0" or float(scale) != self.ratio or abs(int(width) - self.viewport[0]) > 2
                or abs(int(height) - self.viewport[1]) > 2 or cached not in ("0", "1")
                or (cached == "1" and (not i or page))):
            raise ValueError(f"Invalid page presentation {view}")
        if i:
            if self.started is None or self.started >= now:
                raise ValueError("Missing or out-of-order navigation start")
            article = page or self.order[i - 1]
            same = urlsplit(self.urls[article]).hostname == urlsplit(self.urls[0]).hostname
            key = ("open" if page else "back") + ("_same_ms" if same else "_cross_ms")
            self.durations[key].append(round(1000 * (now - self.started), 2))
            if not page:
                self.restored.append(cached == "1")
        self.index = i
        self.started = None
        if i + 1 == len(self.order):
            return ""
        return "back" if page else self.urls[self.order[i + 1]]

    def result(self):
        if self.index + 1 != len(self.order) or any(len(v) * 2 != len(self.urls) - 1 for v in self.durations.values()):
            raise ValueError("Incomplete or unbalanced reading pass")
        return {**self.durations, "restored_from_page_cache": self.restored}


def measure(browser, bounds, ratio):
    done = threading.Event()
    failures = []

    class ReadingHandler(Handler):
        document_cache = "private, max-age=300"

        def do_GET(self):
            now = CLOCK()
            path, _, query = self.path.partition("?")
            document, _, event = path.rpartition("/")
            if event not in ("arrive", "depart") or document not in pages.documents:
                return super().do_GET()
            index = pages.documents[document]
            reply = b""
            try:
                with pages.lock:
                    if event == "depart":
                        session.depart(index, now)
                    else:
                        reply = session.arrive(index, query, now).encode()
                        if not reply:
                            done.set()
            except ValueError as error:
                failures.append(error)
                done.set()
                self.send_error(400)
                return
            self.send_response(200)
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Type", "text/plain")
            self.send_header("Content-Length", str(len(reply)))
            self.end_headers()
            self.wfile.write(reply)

    with workload(13, sites=2, handler=ReadingHandler) as (folder, pages):
        session = Reading(pages.urls, VIEWPORT, ratio)
        for path, i in pages.documents.items():
            pages.pages[path] = PAGE.replace(b"@TAB@", str(i).encode())
        with Browser(browser, folder, pages.urls[:1], bounds) as app:
            if not done.wait(45):
                raise TimeoutError(f"Reading stopped at step {session.index}")
            if failures:
                raise failures[0]
            app.find_window()
            app.close()
        if set(pages.requests) != set(range(13)):
            raise ValueError("Missing requested document")
        return {**session.result(), "document_requests": len(pages.requests)}


def main():
    ctypes.windll.user32.SetThreadDpiAwarenessContext(ctypes.c_void_p(-4))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--trials", type=int, default=3)
    args = parser.parse_args()
    if args.trials < 1:
        parser.error("Use at least one trial.")
    names = ["Blood", "Chrome", "Edge"]
    calibration = {name: calibrate(name, VIEWPORT) for name in names}
    if len({ratio for _, ratio in calibration.values()}) != 1:
        raise ValueError("Browser device pixel ratios differ.")
    output = WORK / time.strftime("reading-%Y%m%d-%H%M%S.json")
    runs = []
    data = {"fixture_sha256": hashlib.sha256(PAGE).hexdigest(), "windows": platform.version(),
            "builds": {name: version(executable(name)) for name in names}, **blood_build(),
            "trials": args.trials, "calibration": calibration, "viewport_css": VIEWPORT,
            "runs": runs, "complete": False}
    print(output.relative_to(ROOT), flush=True)
    for trial in range(args.trials):
        offset = trial % len(names)
        for name in names[offset:] + names[:offset]:
            result = {"trial": trial + 1, "browser": name, **before_trial(), **measure(name, *calibration[name])}
            runs.append(result)
            print(name, trial + 1, {key: median(result[key]) for key in FIELDS}, flush=True)
            output.write_text(json.dumps(data, indent=2), encoding="utf-8")
    data["medians"] = {
        name: {key: round(median(median(r[key]) for r in runs if r["browser"] == name), 3) for key in FIELDS}
        for name in names
    }
    data["complete"] = True
    output.write_text(json.dumps(data, indent=2), encoding="utf-8")
    print(data["medians"])


if __name__ == "__main__":
    main()
