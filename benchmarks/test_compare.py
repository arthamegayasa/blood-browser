"""Static checks for how benchmark samples are accepted and reported."""
import unittest
from pathlib import Path
from unittest.mock import patch
from urllib.parse import urlparse

from compare import decode_signal, summarize, validate_cycle, workload
from windows import Browser


class SampleTests(unittest.TestCase):
    def test_desktop_trials_keep_the_resolver_limit_without_a_first_tab_infobar(self):
        with patch("windows.executable", return_value=Path("browser.exe")):
            for name in ("Chrome", "Edge"):
                for urls in ([], ["http://127.0.0.1/"]):
                    flags = Browser(name, Path("isolated"), urls).command()
                    self.assertIn("--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.*", flags)
                    self.assertIn("--test-type=browser", flags)
                    self.assertIn("--user-data-dir=isolated", flags)
                    self.assertNotIn("--no-sandbox", flags)

    def test_transient_window_size_cannot_win_a_timing_sample(self):
        with workload(1) as (_, fixture):
            fixture.target = (1040, 612, 1.375)
            path = "/" + fixture.key + "/0/frame?"
            fixture.signal(path + "1040,668,1.375")
            fixture.signal(path + "1040,612,1")
            self.assertEqual(fixture.frames, [])
            fixture.signal(path + "1040,612,1.375")
            self.assertEqual(len(fixture.frames), 1)
            self.assertEqual(fixture.wait_frame(0), fixture.frames[0])
            self.assertEqual(fixture.sizes[0], fixture.target)
            self.assertEqual(fixture.rejected_frames, 2)
            fixture.reset()
            self.assertEqual(fixture.rejected_frames, 0)

    def test_unrelated_requests_are_ignored(self):
        self.assertIsNone(decode_signal("/other/0/frame", "trial", 3))
        self.assertIsNone(decode_signal("/trial/1/page", "trial", 3))
        self.assertIsNone(decode_signal("/trial/3/frame", "trial", 3))
        self.assertIsNone(decode_signal("/trial/-1/frame", "trial", 3))
        self.assertEqual(decode_signal("/trial/2/frame", "trial", 3), (2, "frame"))

    def test_separate_sites_are_distinct_loopback_addresses(self):
        with workload(4, sites=3) as (_, fixture):
            hosts = [urlparse(url).hostname for url in fixture.urls]
            self.assertEqual(hosts, ["127.0.0.1", "127.0.0.2", "127.0.0.3", "127.0.0.1"])

    def test_twenty_tabs_must_all_activate_and_wrap(self):
        validate_cycle([0, 1, 2, 0], 3)
        validate_cycle([2, 0, 1, 2], 3)
        for missed in ([0, 1, 0, 1], [0, 1, 2, 1], [0, 1, 0], [0, 1, 3, 0]):
            with self.assertRaises(ValueError):
                validate_cycle(missed, 3)

    def test_report_separates_lazy_restore_and_rejects_partial_all_loaded_time(self):
        base = {"browser": "Blood", "tabs": 20, "restore": True, "loaded_at_sample": 1}
        initial = {**base, "restore": False, "loaded_at_sample": 20, "all_initialized_ms": 972}
        restore, fresh = summarize([base, {**base, "loaded_at_sample": 20, "all_initialized_ms": 834},
                                    {**base, "loaded_at_sample": 3}, initial])
        self.assertEqual(restore["loaded_at_sample"], 3)
        self.assertEqual(restore["loaded_range"], [1, 20])
        self.assertNotIn("all_initialized_ms", restore)
        self.assertEqual(fresh["samples"], 1)
        self.assertEqual(fresh["all_initialized_ms"], 972)


if __name__ == "__main__":
    unittest.main()
