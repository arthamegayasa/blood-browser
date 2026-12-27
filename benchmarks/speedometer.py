"""Run WebKit Speedometer 3.1 on loopback in isolated Windows desktops."""
import argparse
import ctypes
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import statistics
import subprocess
import threading
import time
from urllib.parse import unquote
from zipfile import ZipFile

import win32event
import win32gui
import win32process

import compare
from windows import Browser, ROOT, executable, version

REVISION = "1386415be8fef2f6b6bbdbe1828872471c5d802a"
SHA256 = "e66df431922fd35d027d4efff047843eb4fe0bfa05d37fe4487b483f7149f076"
WORK = ROOT / ".scratch" / "speedometer"
VIEWPORT = (1040, 720)
SUITES, STEPS = 20, 58
TYPES = {
    ".mjs": "text/javascript", ".js": "text/javascript", ".css": "text/css",
    ".html": "text/html", ".json": "application/json", ".svg": "image/svg+xml",
    ".png": "image/png", ".jpg": "image/jpeg", ".jpeg": "image/jpeg",
    ".ico": "image/x-icon", ".csv": "text/csv", ".tsv": "text/tab-separated-values",
}

# Observe the official result view. Never replace the runner, the benchmark client,
# requestAnimationFrame or the scoring functions. No requests go to BrowserBench.
REPORTER = b"""<script>
(() => {
    const size = () => [innerWidth, innerHeight, devicePixelRatio];
    const initial = size();
    let visible = !document.hidden;
    document.addEventListener("visibilitychange", () => { if (document.hidden) visible = false; });
    window.addEventListener("hashchange", () => {
        if (location.hash !== "#summary") return;
        const client = window.benchmarkClient;
        const score = client.metrics?.Score;
        const scores = score?.values || [];
        const result = {
            valid: document.getElementById("summary").classList.contains("valid"),
            score: score?.mean, delta: score?.delta, scores,
            suites: client.suitesCount, steps: client.stepCount, finished: client._finishedTestCount,
            counts: scores.map((_, i) => client.metrics["Iteration-"+i+"-Total"]?.values.length),
            viewport: size(), visible, focused: document.hasFocus(),
            sized: initial.every((n,i) => n === size()[i]) &&
                   document.getElementById("screen-size-warning").style.display === "none"
        };
        fetch("/report/@TOKEN@?" + encodeURIComponent(JSON.stringify(result)));
    });
})();
</script>"""


def assets():
    """Serve an allowlist of published files from the verified, pinned source archive."""
    archive = WORK / "Speedometer-3.1.zip"
    source_path = archive if archive.exists() else archive.with_suffix(".part")
    if source_path.resolve() != source_path:
        raise ValueError("Expected a local Speedometer archive.")
    if source_path != archive:
        subprocess.run(["curl.exe", "--fail", "--silent", "--show-error", "--retry", "3",
                        "--proto", "=https", f"https://codeload.github.com/WebKit/Speedometer/zip/{REVISION}",
                        "--output", str(source_path)], check=True, cwd=WORK)
    with source_path.open("rb") as data:
        if hashlib.file_digest(data, "sha256").hexdigest() != SHA256:
            raise ValueError("Speedometer 3.1 archive did not match the pinned SHA-256.")
    if source_path != archive:
        source_path.replace(archive)
    prefix = f"Speedometer-{REVISION}/"
    with ZipFile(archive) as source:
        return {"/" + name.removeprefix(prefix): source.read(name)
                for name in source.namelist() if name == prefix + "index.html"
                or (name.startswith(prefix + "resources/") and not name.endswith("/"))}


class SuiteHandler(compare.Handler):
    def do_GET(self):
        server = self.server
        path, _, query = self.path.partition("?")
        if self.headers.get("Host") != f"127.0.0.1:{server.server_port}":
            return self.send_error(403)
        if path == f"/report/{server.key}" and self.headers.get("Sec-Fetch-Site") == "same-origin":
            self.send_response(204)
            self.end_headers()
            server.result = json.loads(unquote(query))
            server.done.set()
            return
        path = unquote(path)
        if path.endswith("/"):
            path += "index.html"
        body = server.assets.get(path)
        if body is None:
            server.missing.add(path)
            return self.send_error(404)
        if path == "/index.html":
            script = REPORTER.replace(b"@TOKEN@", server.key.encode())
            body = body.replace(b"</body>", script + b"</body>")
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Content-Type", TYPES.get(Path(path).suffix, "application/octet-stream"))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)


def validate(result, iterations, ratio):
    def positive(x):
        return type(x) in (int, float) and math.isfinite(x) and x > 0

    if (result.get("valid") is not True or result.get("suites") != SUITES or
            result.get("steps") != STEPS * iterations or result.get("finished") != STEPS * iterations or
            result.get("counts") != [SUITES] * iterations):
        raise ValueError(f"Incomplete suite ({result.get('finished')} steps).")
    viewport = result.get("viewport", [])
    if (result.get("visible") is not True or result.get("sized") is not True
            or type(result.get("focused")) is not bool or len(viewport) != 3
            or not all(map(positive, viewport)) or viewport[2] != ratio
            or any(abs(real - goal) > 2 for real, goal in zip(viewport, VIEWPORT))):
        raise ValueError(f"Hidden or mismatched viewport {result.get('viewport')}.")
    scores = result["scores"]
    if (len(scores) != iterations or not all(map(positive, scores)) or not positive(result["score"])
            or not math.isclose(result["score"], statistics.mean(scores))
            or (iterations > 1 and not positive(result.get("delta")))):
        raise ValueError("Missing or inconsistent Speedometer scores.")


def measure(name, files, bounds, ratio, smoke):
    with compare.workload(1) as (folder, server):
        server.RequestHandlerClass = SuiteHandler
        server.assets, server.done, server.missing = files, threading.Event(), set()
        url = f"http://127.0.0.1:{server.server_port}/?startAutomatically"
        if smoke:
            url += "&iterationCount=1"
        with Browser(name, folder, [url], bounds) as app:
            while not server.done.wait(1):
                if win32event.WaitForSingleObject(app.process, 0) == win32event.WAIT_OBJECT_0:
                    raise RuntimeError(f"{name} exited without a result.")
                if time.perf_counter() - app.start > (75 if smoke else 350):
                    raise TimeoutError(f"{name} did not complete. Missing assets {len(server.missing)}.")
            result = server.result
            result["elapsed_s"] = round(time.perf_counter() - app.start, 1)
            if server.missing:
                raise ValueError(f"Missing fixture files {sorted(server.missing)[:6]}")
            validate(result, 1 if smoke else 10, ratio)
            for hwnd in app.desktop.EnumDesktopWindows():
                if (win32process.GetWindowThreadProcessId(hwnd)[1] == app.pid
                        and win32gui.IsWindowVisible(hwnd)
                        and win32gui.GetWindowText(hwnd).startswith("Speedometer 3.1")):
                    app.window = hwnd
                    break
            if not app.window:
                raise RuntimeError("Missing Speedometer window in private desktop.")
            app.close()
    return result


def main():
    ctypes.windll.user32.SetThreadDpiAwarenessContext(ctypes.c_void_p(-4))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--smoke", action="store_true", help="One iteration per browser. No score report.")
    parser.add_argument("--trials", type=int, default=3)
    parser.add_argument("--browsers", nargs="+", choices=("Blood", "Chrome", "Edge"),
                        default=["Blood", "Chrome", "Edge"])
    args = parser.parse_args()
    if args.trials < 1 or len(set(args.browsers)) != len(args.browsers):
        parser.error("Use unique browsers and at least one trial.")
    if WORK.resolve() != WORK:
        raise RuntimeError("Speedometer needs project-local scratch storage.")
    temp = WORK / "tmp"
    temp.mkdir(parents=True, exist_ok=True)
    os.environ.update({key: str(temp) for key in ("TEMP", "TMP", "TMPDIR")})
    compare.WORK = WORK / "runs"
    files = assets()
    calibration = {name: compare.calibrate(name, VIEWPORT) for name in args.browsers}
    if len({ratio for _, ratio in calibration.values()}) != 1:
        raise ValueError("Browser device pixel ratios differ.")
    print("Calibration", calibration, flush=True)
    runs = []
    data = {
        "benchmark": "Speedometer 3.1", "revision": REVISION, "archive_sha256": SHA256,
        "windows": platform.version(), "calibration": calibration,
        "builds": {name: version(executable(name)) for name in args.browsers},
        "runs": runs, "complete": False, "trials": args.trials,
    }
    if "Blood" in args.browsers:
        release = executable("Blood").parent
        data["cef_version"] = version(release / "libcef.dll")
        data["blood_dll_sha256"] = {
            name: hashlib.sha256((release / name).read_bytes()).hexdigest()
            for name in ("Blood.dll", "pulse.dll")
        }
    output = WORK / time.strftime("results-%Y%m%d-%H%M%S.json")
    focus = set()
    for trial in range(1 if args.smoke else args.trials):
        start = trial % len(args.browsers)
        for name in args.browsers[start:] + args.browsers[:start]:
            print(f"{name} trial {trial+1}", flush=True)
            sample = measure(name, files, *calibration[name], args.smoke)
            focus.add(sample["focused"])
            if len(focus) != 1:
                raise ValueError("Browser focus conditions differ.")
            print(f"  {sample['finished']} steps in {sample['elapsed_s']}s, "
                  f"viewport {sample['viewport']}, focused {sample['focused']}", flush=True)
            if not args.smoke:
                print(f"  Speedometer 3.1 {sample['score']:.3f}", flush=True)
                runs.append({"browser": name, "trial": trial + 1, **sample})
                output.write_text(json.dumps(data, indent=2), encoding="utf-8")
    if args.smoke:
        print("Smoke passed. Single iterations are excluded from score reports.")
        return
    if len(runs) != len(args.browsers) * args.trials:
        raise ValueError("Incomplete sample.")
    data["median_scores"] = {
        name: statistics.median(r["score"] for r in runs if r["browser"] == name)
        for name in args.browsers
    }
    data["complete"] = True
    output.write_text(json.dumps(data, indent=2), encoding="utf-8")
    print(output.relative_to(ROOT), data["median_scores"])


if __name__ == "__main__":
    main()
