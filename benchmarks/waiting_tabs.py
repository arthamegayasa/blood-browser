"""Compare visits to restored Blood tabs with and without Load waiting tabs."""
import argparse
import ctypes
import hashlib
import json
from statistics import median
import sys
import time

from compare import CLOCK, PAGE, ROOT, WORK, TrialWindow, calibrate, cycle, workload
from windows import before_trial, blood_build, executable, version


def check_pages(fixture, prepared):
    expected = list(range(len(fixture.urls))) if prepared else [0]
    with fixture.lock:
        if sorted(fixture.requests) != expected or sorted(fixture.ready) != expected:
            raise ValueError("The requested or initialized pages do not match the restore mode.")
        if set(fixture.sizes) != {0}:
            raise ValueError("Unexpected activity before the first tab switch.")
        return len(fixture.ready)


def measure(display, folder, fixture, prepared, command):
    load = before_trial()
    with display.launch("Blood", folder, fixture, restore=True) as app:
        first, _ = fixture.wait_frame(app.start)
        time.sleep(.75)
        app.find_window()
        fixture.checked_viewport(first)
        before = check_pages(fixture, False)
        preparation = None
        if prepared:
            start = CLOCK()
            command(app, "Load waiting tabs")
            fixture.wait_all()
            preparation = round((CLOCK() - start) * 1000, 2)
        time.sleep(4)
        memory = app.memory()
        ready = check_pages(fixture, prepared)
        timings = cycle(app, fixture, first)
        fixture.wait_all()
        app.close()
        return {
            **load, **memory, "prepared": prepared, "tabs": len(timings),
            "ready_before_command": before, "ready_before_cycle": ready,
            "preparation_ms": preparation, "switch_ms": timings,
            "switch_median_ms": round(median(timings), 2),
        }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--trials", type=int, default=6)
    args = parser.parse_args()
    if args.trials < 1:
        parser.error("Use at least one trial.")

    # Use the same private-desktop command palette helper as the UI tests.
    sys.path.insert(0, str(ROOT / "tests"))
    from vertical import command

    ctypes.windll.user32.SetThreadDpiAwarenessContext(ctypes.c_void_p(-4))
    viewport = (1040, 612)
    bounds, ratio = calibrate("Blood", viewport)
    display = TrialWindow(bounds, viewport, ratio)
    output = WORK / time.strftime("waiting-%Y%m%d-%H%M%S.json")
    report = {
        "version": version(executable("Blood")), **blood_build(),
        "fixture_sha256": hashlib.sha256(PAGE).hexdigest(), "trials": args.trials,
        "viewport_css": viewport, "device_pixel_ratio": ratio, "complete": False, "runs": [],
    }
    for i in range(args.trials):
        for count in (20, 100):
            with workload(count) as (folder, fixture):
                # Reopen the same disposable session twice. Each cycle wraps to tab zero.
                with display.launch("Blood", folder, fixture) as app:
                    first, _ = fixture.wait_frame(app.start)
                    fixture.wait_all()
                    width, height, scale = fixture.checked_viewport(first)
                    app.find_window(minimum_client=(int(width * scale), int(height * scale)))
                    app.close()
                for prepared in ((True, False) if i % 2 else (False, True)):
                    row = {"trial": i + 1, **measure(display, folder, fixture, prepared, command)}
                    report["runs"].append(row)
                    print({k: v for k, v in row.items() if k != "switch_ms"}, flush=True)
                    output.write_text(json.dumps(report, indent=2), encoding="utf-8")
    report["complete"] = True
    output.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(output.relative_to(ROOT))


if __name__ == "__main__":
    main()
