"""Time native controls and first page after a real 100-tab restart."""
import argparse
import ctypes
import json
from statistics import median
import time

import win32api
import win32con
import win32gui
import win32process

from compare import Browser, CLOCK, ROOT, WORK, workload
from windows import before_trial, blood_build, executable, version

USER = ctypes.WinDLL("user32", use_last_error=True)


def respond(hwnd, message, wparam=0, lparam=0):
    win32gui.SendMessageTimeout(hwnd, message, wparam, lparam, win32con.SMTO_ABORTIFHUNG, 5000)


def first_window(app):
    while CLOCK() < app.start + 15:
        try:
            entries = app.desktop.EnumDesktopWindows()
        except win32api.error as error:
            if error.winerror:
                raise
            entries = []
        for entry in entries:
            hwnd = int(entry)
            if (win32process.GetWindowThreadProcessId(hwnd)[1] == app.pid and
                    win32gui.GetClassName(hwnd) == "BloodWindow" and win32gui.IsWindowVisible(hwnd)):
                app.window = hwnd
                respond(hwnd, win32con.WM_NULL)
                return hwnd
        time.sleep(.002)
    raise TimeoutError("Blood failed to show a responsive window.")


def click(hwnd, x, y):
    scale = USER.GetDpiForWindow(hwnd) / 96
    point = round(x * scale) | (round(y * scale) << 16)
    respond(hwnd, win32con.WM_LBUTTONDOWN, win32con.MK_LBUTTON, point)
    respond(hwnd, win32con.WM_LBUTTONUP, 0, point)
    respond(hwnd, win32con.WM_PAINT)


def sample(count):
    with workload(count) as (folder, fixture):
        with Browser("Blood", folder, fixture.urls) as app:
            first_window(app)
            fresh_controls = (CLOCK() - app.start) * 1000
            fixture.wait_all()
            _, first_visible = fixture.wait_frame(app.start)
            fresh_visible = (first_visible - app.start) * 1000
            time.sleep(.6)
            app.close()
        fixture.reset()
        with Browser("Blood", folder, []) as app:
            hwnd = first_window(app)
            controls = (CLOCK() - app.start) * 1000
            first, stamp = fixture.wait_frame(app.start)
            time.sleep(.75)
            if first != 0 or set(fixture.ready) != {0}:
                raise RuntimeError("Unexpected page activity during restore")
            if win32gui.GetClientRect(hwnd)[2] * 96 / USER.GetDpiForWindow(hwnd) < 850:
                raise RuntimeError("The controls test requires a visible vertical tab bar.")
            result = {
                "tabs": count, "window_responded_ms": round(controls, 2),
                "fresh_window_responded_ms": round(fresh_controls, 2),
                "fresh_first_visible_ms": round(fresh_visible, 2),
                "first_visible_ms": round((stamp - app.start) * 1000, 2),
                "loaded_before_input": len(fixture.ready),
            }
            start = CLOCK()
            click(hwnd, 211, 73)
            edit = win32gui.GetDlgItem(hwnd, 12)
            if not win32gui.IsWindowVisible(edit):
                raise RuntimeError("Tab search did not appear")
            win32gui.SendMessage(edit, win32con.WM_SETTEXT, 0, f"Workspace {count-1}")
            respond(hwnd, win32con.WM_PAINT)
            result["open_and_filter_ms"] = round((CLOCK() - start) * 1000, 2)
            start = CLOCK()
            respond(edit, win32con.WM_KEYDOWN, win32con.VK_RETURN)
            selected, stamp = fixture.wait_frame(start, previous=first)
            if selected != count-1:
                raise RuntimeError("Last restored tab was not selected")
            result["selected_page_ms"] = round(1000 * (stamp - start), 2)
            start = CLOCK()
            click(hwnd, 65, 114)
            if not win32gui.IsWindowVisible(win32gui.GetDlgItem(hwnd, 11)):
                raise RuntimeError("New tab search did not appear")
            result["new_tab_ms"] = round(1000 * (CLOCK() - start), 2)
            app.close()
            return result


def main():
    USER.SetThreadDpiAwarenessContext(ctypes.c_void_p(-4))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--trials", type=int, default=3)
    parser.add_argument("--tabs", type=int, default=100)
    args = parser.parse_args()
    if args.trials < 1 or not 2 <= args.tabs <= 100:
        parser.error("Use at least one trial and 2-100 tabs.")
    app = executable("Blood")
    report = {"version": version(app), "settings": vars(args), "runs": [], **blood_build()}
    for _ in range(args.trials):
        run = {**before_trial(), **sample(args.tabs)}
        print(run, flush=True)
        report["runs"].append(run)
    report["medians"] = {field: round(median(row[field] for row in report["runs"]), 2)
                         for field in report["runs"][0] if field.endswith("_ms")}
    report["complete"] = True
    path = WORK / (time.strftime("controls-%Y%m%d-%H%M%S") + ".json")
    path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(report["medians"], path.relative_to(ROOT))


if __name__ == "__main__":
    main()
