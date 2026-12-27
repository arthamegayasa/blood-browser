"""Static checks for how benchmark samples are accepted and reported."""
import unittest
from pathlib import Path
from unittest.mock import patch
from urllib.parse import urlparse

from compare import TrialWindow, decode_signal, measure, summarize, validate_cycle, workload
from windows import Browser


class SampleTests(unittest.TestCase):
    display = TrialWindow((1280, 800), (1040, 612), 1)

    def test_trial_window_reuses_calibration_but_resets_page_signals(self):
        with workload(2) as (folder, fixture), patch("compare.Browser") as browser:
            fixture.record_get(f"/{fixture.key}/1")
            fixture.signal(f"/{fixture.key}/1/ready")
            self.display.launch("Blood", folder, fixture, restore=True)
            browser.assert_called_once_with("Blood", folder, [], (1280, 800))
            self.assertEqual(fixture.target, (1040, 612, 1))
            self.assertEqual(fixture.requests, ())
            self.assertFalse(fixture.ready)

    def test_desktop_trials_keep_the_resolver_limit_without_a_first_tab_infobar(self):
        with patch("windows.executable", return_value=Path("browser.exe")):
            for name in ("Chrome", "Edge"):
                for urls in ([], ["http://127.0.0.1/"]):
                    flags = Browser(name, Path("isolated"), urls).command()
                    self.assertIn("--host-resolver-rules=MAP * ~NOTFOUND, EXCLUDE 127.0.0.*", flags)
                    self.assertIn("--test-type=browser", flags)
                    self.assertIn("--user-data-dir=isolated", flags)
                    self.assertNotIn("--no-sandbox", flags)

    def test_loopback_avoids_browser_restricted_ports_even_with_a_low_os_port_range(self):
        # Windows can assign port 10080 to a listener bound to port zero.
        with workload(20, sites=20) as (_, fixture):
            self.assertTrue(all(49152 <= urlparse(url).port <= 65535 for url in fixture.urls))

    def test_listener_retries_an_occupied_port_without_reusing_it(self):
        import secrets

        with workload(1) as (_, first):
            random_port = secrets.randbelow
            selected = [first.server_port - 49152]

            def choose(limit):
                return selected.pop() if selected else random_port(limit)

            with patch("compare.secrets.randbelow", side_effect=choose) as draw, workload(1) as (_, second):
                self.assertGreaterEqual(draw.call_count, 2)
                self.assertNotEqual(first.server_port, second.server_port)

    def test_cpu_sampling_waits_for_headroom_but_never_discards_timed_runs(self):
        from windows import before_trial

        with patch("windows.time.sleep"), patch("windows.system_times",
                side_effect=[(0, 0), (20, 100), (106, 200)]):
            self.assertEqual(before_trial(), {"machine_cpu_before_pct": 14, "preflight_samples": 2})
        with patch("windows.time.sleep"), patch("windows.system_times",
                side_effect=[(0, 0), (10, 100), (40, 200)]):
            self.assertEqual(before_trial(limit=2), {"machine_cpu_before_pct": 70, "preflight_samples": 2})

    def test_requests_are_visible_before_documents_send_ready_on_each_origin(self):
        from http.client import HTTPConnection

        with workload(2, sites=2) as (_, fixture):
            for i, url in enumerate(fixture.urls):
                target = urlparse(url)
                conn = HTTPConnection(target.hostname, target.port, timeout=3)
                try:
                    conn.request("GET", target.path)
                    response = conn.getresponse()
                    self.assertEqual(response.status, 200)
                    self.assertEqual(fixture.requests, tuple(range(i + 1)))
                    self.assertFalse(fixture.ready)
                    response.read()
                finally:
                    conn.close()
            fixture.reset()
            self.assertEqual(fixture.requests, ())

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

    def test_launch_switch_rejects_a_resize_during_the_input_delay(self):
        from compare import measure_launch_switch

        with (workload(2) as (folder, fixture), patch("compare.Browser") as browser,
              patch("compare.CLOCK", return_value=0.0), patch("compare.time") as timer):
            app = browser.return_value.__enter__.return_value
            app.start = 0
            path = f"/{fixture.key}/0/frame?"
            browser.return_value.__enter__.side_effect = lambda: (fixture.signal(path + "1040,612,1") or app)
            timer.sleep.side_effect = lambda _: fixture.signal(path + "1040,818,1")
            app.next_tab.side_effect = AssertionError("No switch should be sent after a resize")
            with self.assertRaisesRegex(ValueError, "Viewport changed"):
                measure_launch_switch("Blood", folder, fixture, self.display)

    def test_launch_switch_does_not_wait_for_the_remaining_tabs(self):
        from compare import measure_launch_switch

        with (workload(3) as (folder, fixture), patch("compare.Browser") as browser,
              patch("compare.CLOCK", return_value=0.0) as clock, patch("compare.time") as timer):
            app = browser.return_value.__enter__.return_value
            app.start = 0
            app.find_window.return_value = [1280, 800]

            def first():
                clock.return_value = .5
                fixture.signal(f"/{fixture.key}/0/ready")
                fixture.signal(f"/{fixture.key}/0/frame?1040,612,1")
                return app

            def switch():
                self.assertEqual(set(fixture.ready), {0})
                self.assertAlmostEqual(clock.return_value, .62)
                clock.return_value = .65
                fixture.signal(f"/{fixture.key}/1/ready")
                fixture.signal(f"/{fixture.key}/1/frame?1040,612,1")
                clock.return_value = .9
                fixture.signal(f"/{fixture.key}/2/ready")

            timer.sleep.side_effect = lambda seconds: setattr(clock, "return_value", clock() + seconds)
            browser.return_value.__enter__.side_effect = first
            app.next_tab.side_effect = switch
            row = measure_launch_switch("Blood", folder, fixture, self.display)
            self.assertEqual(row["loaded_at_sample"], 1)
            self.assertEqual(row["first_visible_ms"], 500)
            self.assertEqual(row["launch_switch_ms"], 30)
            self.assertEqual(row["second_visible_ms"], 650)
            self.assertEqual(row["all_initialized_ms"], 900)
            self.assertEqual(summarize([row])[0]["launch_switch_ms"], 30)
            app.close.assert_called_once()

    def test_repeat_switches_do_not_hide_the_cost_of_deferred_loads(self):
        with (workload(3) as (folder, fixture), patch("compare.Browser") as browser,
              patch("compare.CLOCK", return_value=0.0) as clock, patch("compare.time") as timer):
            app = browser.return_value.__enter__.return_value
            app.start = 0
            app.cpu.return_value = 0
            app.memory.return_value = {}
            app.find_window.return_value = [1280, 800]
            frames = iter([(1, 450), (2, 60), (0, 90), (1, 12), (2, 14), (0, 11), (1, 12)])

            def advance(seconds):
                clock.return_value += seconds

            def show():
                tab, ms = next(frames)
                advance(ms / 1000)
                path = f"/{fixture.key}/{tab}"
                if tab not in fixture.ready:
                    fixture.signal(path + "/ready")
                fixture.signal(path + "/frame?1040,612,1")
                return app

            timer.sleep.side_effect = advance
            browser.return_value.__enter__.side_effect = show
            app.next_tab.side_effect = show
            result = measure("Blood", folder, fixture, True, 4, 5, self.display)
            self.assertEqual(result["loaded_at_sample"], 1)
            self.assertNotIn("all_initialized_ms", result)
            self.assertEqual(result["switch_ms"], [60, 90, 12])
            self.assertEqual(result["switch_median_ms"], 60)
            self.assertEqual(result["switch_p95_ms"], 90)
            self.assertEqual(result["repeat_switch_ms"], [14, 11, 12])
            self.assertEqual(result["repeat_switch_median_ms"], 12)
            self.assertEqual(result["repeat_switch_p95_ms"], 14)

    def test_repeat_statistics_are_aggregated_separately_for_complete_trials(self):
        base = {"browser": "Blood", "tabs": 3, "restore": True, "loaded_at_sample": 1,
                "switch_median_ms": 60, "switch_p95_ms": 90}
        a = {**base, "repeat_switch_median_ms": 12, "repeat_switch_p95_ms": 14}
        b = {**base, "repeat_switch_median_ms": 10, "repeat_switch_p95_ms": 20}
        row, = summarize([a, b])
        self.assertEqual(row["switch_median_ms"], 60)
        self.assertEqual(row["switch_p95_ms"], 90)
        self.assertEqual(row["repeat_switch_median_ms"], 11)
        self.assertEqual(row["repeat_switch_p95_ms"], 17)
        partial, = summarize([a, base])
        self.assertNotIn("repeat_switch_median_ms", partial)
        self.assertNotIn("repeat_switch_p95_ms", partial)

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
