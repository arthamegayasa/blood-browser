"""Use real Chromium visibility signals on a private Windows desktop."""
from concurrent.futures import ThreadPoolExecutor
import ctypes
from ctypes.wintypes import BOOL, DWORD, HANDLE, HWND, LONG
from pathlib import Path
import sys
import time
import unittest

import win32con
import win32gui
import win32process

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "benchmarks"))
from compare import Browser, workload
from desktop import until
from shortcuts import shortcut

WinEvent = ctypes.WINFUNCTYPE(None, HANDLE, DWORD, HWND, LONG, LONG, DWORD, DWORD)
user = ctypes.WinDLL("user32", use_last_error=True)
user.SetWinEventHook.argtypes = [DWORD, DWORD, HANDLE, WinEvent, DWORD, DWORD, DWORD]
user.SetWinEventHook.restype = HANDLE
user.UnhookWinEvent.argtypes = [HANDLE]
user.UnhookWinEvent.restype = BOOL


class TabVisibility(unittest.TestCase):
    def test_restore_switch_preserves_the_host_until_home(self):
        with workload(2) as (folder, fixture):
            with Browser("Blood", folder, fixture.urls) as app:
                fixture.wait_all()
                fixture.wait_frame(app.start)
                app.find_window()
                app.close()
            fixture.reset()
            with Browser("Blood", folder, []) as app:
                self.assertEqual(fixture.wait_frame(app.start)[0], 0)
                time.sleep(.5)
                app.find_window()
                self.assertEqual(fixture.requests, (0,))

                def watch():
                    app.desktop.SetThreadDesktop()
                    host = win32gui.FindWindowEx(app.window, 0, "Chrome_WidgetWin_1", None)
                    self.assertTrue(host and win32gui.IsWindowVisible(host))
                    thread, pid = win32process.GetWindowThreadProcessId(host)
                    self.assertEqual(pid, app.pid)
                    self.assertTrue(thread and pid)
                    events = []

                    @WinEvent
                    def record(hook, event, hwnd, obj, child, tid, timestamp):
                        if hwnd == host and obj == win32con.OBJID_WINDOW and not child:
                            events.append(event)

                    # Only observe the native test pane on the browser's private desktop.
                    hook = user.SetWinEventHook(win32con.EVENT_OBJECT_SHOW, win32con.EVENT_OBJECT_HIDE,
                                                None, record, pid, thread, win32con.WINEVENT_OUTOFCONTEXT)
                    self.assertTrue(hook)
                    try:
                        start = time.perf_counter()
                        app.next_tab()
                        self.assertEqual(fixture.wait_frame(start, previous=0)[0], 1)
                        self.assertTrue(win32gui.IsWindowVisible(host))
                        win32gui.PumpWaitingMessages()
                        self.assertEqual(events, [])

                        # Positive control. Home has native controls and must hide the CEF pane.
                        shortcut(app, "T")
                        until(lambda: not win32gui.IsWindowVisible(host))
                        until(lambda: win32gui.PumpWaitingMessages() or events)
                        self.assertEqual(events, [win32con.EVENT_OBJECT_HIDE])
                    finally:
                        self.assertTrue(user.UnhookWinEvent(hook))

                with ThreadPoolExecutor(max_workers=1) as pool:
                    pool.submit(watch).result()
                app.close()
            self.assertEqual(fixture.requests, (0, 1))

    def test_live_tabs_share_native_surfaces_and_keep_their_documents(self):
        with workload(12) as (folder, fixture):
            visits = []
            original = fixture.signal

            def signal(path):
                endpoint = path.partition("?")[0]
                if endpoint.endswith("/ready"):
                    visits.append(endpoint)
                original(path)

            fixture.signal = signal
            with Browser("Blood", folder, fixture.urls) as app:
                fixture.wait_all()
                first, _ = fixture.wait_frame(app.start)
                self.assertEqual(first, 0)
                app.find_window()
                time.sleep(.25)
                self.assertEqual(set(fixture.sizes), {0})

                widgets = []

                def collect(hwnd, _):
                    if win32gui.GetClassName(hwnd) == "Chrome_WidgetWin_1":
                        widgets.append(hwnd)

                win32gui.EnumChildWindows(app.window, collect, None)
                # Count all native widgets, including those moved offscreen.
                self.assertGreater(len(widgets), 0)
                self.assertLessEqual(len(widgets), 2)
                for expected in [*range(1, 12), 0]:
                    start = time.perf_counter()
                    app.next_tab()
                    visible, _ = fixture.wait_frame(start, previous=(expected - 1) % 12)
                    self.assertEqual(visible, expected)
                app.close()
            self.assertCountEqual(fixture.requests, range(12))
            self.assertCountEqual(visits, [f"/{fixture.key}/{i}/ready" for i in range(12)])

    def test_one_visible_document_and_round_trip(self):
        with workload(2) as (folder, fixture):
            with Browser("Blood", folder, fixture.urls) as app:
                fixture.wait_all()
                fixture.wait_frame(app.start)
                app.find_window()
                time.sleep(.25)
                # Resizes can produce another frame from the same visible tab.
                self.assertEqual({i for i, _ in fixture.frames}, {0})
                for expected in [1, 0]:
                    start = time.perf_counter()
                    app.next_tab()
                    visible, _ = fixture.wait_frame(start, previous=1 - expected)
                    self.assertEqual(visible, expected)
                app.close()


if __name__ == "__main__":
    unittest.main()
