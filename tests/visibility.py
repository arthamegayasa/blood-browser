"""Use real Chromium visibility signals on a private Windows desktop."""
from pathlib import Path
import sys
import time
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "benchmarks"))
from compare import Browser, workload


class TabVisibility(unittest.TestCase):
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
