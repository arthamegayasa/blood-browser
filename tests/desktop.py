"""End-to-end checks on a private desktop, only addressing the test HWNDs."""
import ctypes
from pathlib import Path
import sys
import time
import unittest

import win32con
import win32gui
import win32job
import win32process
import win32event
import win32api
import win32security
from win32com.client import GetObject

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "benchmarks"))
from compare import Browser, WORK, workload

user = ctypes.WinDLL("user32", use_last_error=True)
user.SetThreadDpiAwarenessContext(ctypes.c_void_p(-4))


def until(fn, timeout=8, message="Missing expected state"):
    start = time.perf_counter()
    while time.perf_counter() - start < timeout:
        value = fn()
        if value:
            return value
        time.sleep(0.04)
    raise AssertionError(message)


def click(app, x, y, middle=False):
    scale = user.GetDpiForWindow(int(app.window)) / 96
    point = round(x * scale) + (round(y * scale) << 16)
    msg = win32con.WM_MBUTTONUP if middle else win32con.WM_LBUTTONUP
    win32gui.SendMessageTimeout(app.window, msg, 0, point, win32con.SMTO_ABORTIFHUNG, 2000)


def enter(app, control, text):
    edit = win32gui.GetDlgItem(app.window, control)
    # A restored title can be visible just before the associated control is shown.
    until(lambda: win32gui.IsWindowVisible(edit), timeout=2, message=f"Edit control {control} is hidden")
    win32gui.SendMessage(edit, win32con.WM_SETTEXT, 0, text)
    win32gui.PostMessage(edit, win32con.WM_KEYDOWN, win32con.VK_RETURN, 0)


def text(app, control=10):
    buf = ctypes.create_unicode_buffer(4096)
    user.SendMessageW(int(win32gui.GetDlgItem(app.window, control)), win32con.WM_GETTEXT,
                      len(buf), ctypes.byref(buf))
    return buf.value


def title(app):
    return win32gui.GetWindowText(app.window)


def main_window(app):
    try:
        for hwnd in app.desktop.EnumDesktopWindows():
            if (win32process.GetWindowThreadProcessId(hwnd)[1] == app.pid and
                    win32gui.GetClassName(hwnd) == "BloodWindow" and win32gui.IsWindowVisible(hwnd)):
                return int(hwnd)
    except win32api.error:
        pass
    return None


def ready(app):
    app.window = until(lambda: main_window(app), message="No Blood window")
    until(lambda: "Blood" in title(app))
    return app.window


def wait_title(app, value):
    until(lambda: title(app).startswith(value), message="Window title did not become " + value)


class DesktopTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        WORK.mkdir(exist_ok=True, parents=True)

    def test_address_and_search_tabs(self):
        with workload(2) as (folder, pages):
            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "New tab")
                enter(app, 11, pages.urls[0])
                wait_title(app, "Workspace 0")
                self.assertEqual(text(app), pages.urls[0])
                click(app, 65, 114)
                wait_title(app, "New tab")
                enter(app, 10, pages.urls[1])
                wait_title(app, "Workspace 1")
                click(app, 211, 73)
                enter(app, 12, "Workspace 0")
                wait_title(app, "Workspace 0")
                self.assertEqual(text(app), pages.urls[0])
                app.close()

    def test_collapsed_sidebar_retains_visible_switchable_tabs(self):
        with workload(2) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                wait_title(app, "Workspace 0")
                click(app, 211, 26)
                time.sleep(.15)
                click(app, 27, 191)
                wait_title(app, "Workspace 1")
                click(app, 27, 151)
                wait_title(app, "Workspace 0")
                app.close()

    def test_history_and_bookmarks_persist_across_restart(self):
        with workload(1) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_frame(app.start)
                wait_title(app, "Workspace 0")
                width = win32gui.GetClientRect(app.window)[2] * 96 // user.GetDpiForWindow(int(app.window))
                click(app, width-265, 28)
                click(app, 65, 114)
                wait_title(app, "New tab")
                app.close()
            with Browser("Blood", folder, []) as app:
                ready(app)
                wait_title(app, "New tab")
                height = win32gui.GetClientRect(app.window)[3] * 96 // user.GetDpiForWindow(int(app.window))
                for icon in (33, 76):  # Bookmarks, then History.
                    click(app, icon, height-27)
                    enter(app, 12, "Workspace")
                    wait_title(app, "Workspace 0")
                    click(app, 65, 114)
                    wait_title(app, "New tab")
                app.close()

    def test_close_middle_tab_keeps_neighbour_and_process_alive(self):
        with workload(3) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                click(app, 75, 193)
                wait_title(app, "Workspace 1")
                click(app, 75, 193, middle=True)
                wait_title(app, "Workspace 2")
                app.next_tab()
                wait_title(app, "Workspace 0")
                app.next_tab()
                wait_title(app, "Workspace 2")
                app.close()

    def test_crash_restore_only_fetches_active_url(self):
        with workload(4) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_all()
                click(app, 75, 231)
                wait_title(app, "Workspace 2")
                time.sleep(.65)
                win32job.TerminateJobObject(app.job, 9)
                self.assertEqual(win32event.WaitForSingleObject(app.process, 5000), win32event.WAIT_OBJECT_0)
            time.sleep(.4)  # Let Chromium's singleton and crash handlers release the terminated job.
            pages.reset()
            with Browser("Blood", folder, []) as app:
                ready(app)
                self.assertEqual(pages.wait_frame(app.start)[0], 2)
                time.sleep(.4)
                self.assertEqual(list(pages.ready), [2])
                start = time.perf_counter()
                app.next_tab()
                wait_title(app, "Workspace 3")
                self.assertEqual(pages.wait_frame(start)[0], 3)
                # An unused blank renderer must never contact deferred sites.
                time.sleep(.35)
                self.assertEqual(set(pages.ready), {2, 3})
                self.assertEqual(text(app), pages.urls[3])
                app.close()

    def test_renderer_integrity(self):
        with workload(1) as (folder, pages):
            with Browser("Blood", folder, pages.urls) as app:
                ready(app)
                pages.wait_frame(app.start)
                levels = []
                def collect(hwnd, _):
                    if win32gui.GetClassName(hwnd) == "Chrome_RenderWidgetHostHWND":
                        levels.append(win32process.GetWindowThreadProcessId(hwnd)[1])
                win32gui.EnumChildWindows(app.window, collect, None)
                self.assertTrue(levels)
                wmi = GetObject(r"winmgmts:root\cimv2")
                renderers = []
                for pid in app.pids():
                    process = win32api.OpenProcess(win32con.PROCESS_QUERY_LIMITED_INFORMATION, False, pid)
                    self.assertTrue(win32job.IsProcessInJob(process, app.job))
                    args = wmi.Get(f'Win32_Process.Handle="{pid}"').CommandLine
                    if "--type=renderer" not in (args or "").split():
                        process.Close()
                        continue
                    token = win32security.OpenProcessToken(process, win32con.TOKEN_QUERY)
                    sid = win32security.GetTokenInformation(token, win32security.TokenIntegrityLevel)
                    if isinstance(sid, tuple):
                        sid = sid[0]
                    renderers.append(sid.GetSubAuthority(sid.GetSubAuthorityCount()-1))
                    token.Close()
                    process.Close()
                self.assertTrue(renderers, "No Chromium renderer identified in the test job")
                self.assertEqual(set(renderers), {0}, "Every renderer must run at untrusted integrity")
                app.close()


if __name__ == "__main__":
    unittest.main()
