"""Use real Chromium visibility signals on a private Windows desktop."""
from pathlib import Path
import sys
import time
import unittest

import win32gui

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "benchmarks"))
from compare import Browser, workload


class TabVisibility(unittest.TestCase):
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
