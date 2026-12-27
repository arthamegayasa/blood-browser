"""Time typing and painting real History results against 5,000 local records."""
import argparse
import ctypes
from contextlib import closing
import json
import sqlite3
from statistics import median
import time

import win32con
import win32gui

from compare import Browser, CLOCK, ROOT, WORK, workload
from native_controls import USER, click, first_window, respond
from windows import before_trial, blood_build, executable, version

QUERY = "research"
COUNT = 5000


def seed(folder, urls):
    with closing(sqlite3.connect(folder / "browser.sqlite3")) as db, db:
        db.execute("CREATE TABLE history(url TEXT UNIQUE NOT NULL, title TEXT NOT NULL)")
        # Make the oldest item the only complete match. The first two letters
        # also match every newer title. Both destinations stay on loopback.
        db.execute("INSERT INTO history VALUES (?, ?)", (urls[0], "Research archive"))
        db.executemany("INSERT INTO history VALUES (?, ?)",
                       ((f"{urls[1]}#report-{i}", f"Report {i} · Weekly notes for project {i % 25}")
                        for i in range(1, COUNT)))


def sample():
    with workload(2) as (folder, fixture):
        seed(folder, fixture.urls)
        with Browser("Blood", folder, []) as app:
            hwnd = first_window(app)
            scale = USER.GetDpiForWindow(hwnd) / 96
            width, height = win32gui.GetClientRect(hwnd)[2:]
            if width / scale < 850:
                raise RuntimeError("History test requires the full vertical sidebar.")
            time.sleep(.25)
            field = win32gui.GetDlgItem(hwnd, 12)
            start = CLOCK()
            click(hwnd, 76, height / scale - 27)
            while not win32gui.IsWindowVisible(field):
                if CLOCK() - start > 5:
                    raise TimeoutError("History did not appear.")
                time.sleep(.002)
            respond(hwnd, win32con.WM_PAINT)
            opened = round((CLOCK() - start) * 1000, 2)
            costs = []
            for char in QUERY:
                time.sleep(.12)
                start = CLOCK()
                respond(field, win32con.WM_CHAR, ord(char))
                respond(hwnd, win32con.WM_PAINT)
                costs.append(round((CLOCK() - start) * 1000, 2))
            if fixture.requests:
                raise ValueError("Searching must not navigate to a result.")
            start = CLOCK()
            respond(field, win32con.WM_KEYDOWN, win32con.VK_RETURN)
            selected, _ = fixture.wait_frame(start)
            if selected != 0 or fixture.requests != (0,) or set(fixture.ready) != {0}:
                raise ValueError("The oldest matching history item was not selected.")
            app.close()
            return {"open_ms": opened, "keystrokes_ms": costs, "median_ms": round(median(costs), 2),
                    "slowest_ms": max(costs), "selected": selected}


def main():
    USER.SetThreadDpiAwarenessContext(ctypes.c_void_p(-4))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--trials", type=int, default=3)
    args = parser.parse_args()
    if args.trials < 1:
        parser.error("Use at least one trial.")
    data = {"version": version(executable("Blood")), "query": QUERY, "count": COUNT,
            "runs": [], **blood_build()}
    for _ in range(args.trials):
        run = {**before_trial(), **sample()}
        print(run, flush=True)
        data["runs"].append(run)
    data["medians"] = {field: round(median(row[field] for row in data["runs"]), 2)
                       for field in ("open_ms", "median_ms", "slowest_ms")}
    data["complete"] = True
    path = WORK / time.strftime("history-%Y%m%d-%H%M%S.json")
    path.write_text(json.dumps(data, indent=2), encoding="utf-8")
    print(data["medians"], path.relative_to(ROOT))


if __name__ == "__main__":
    main()
