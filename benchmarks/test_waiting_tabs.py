"""Keep the costs of explicit loading separate from ordinary session restore."""
import unittest

from compare import workload
from waiting_tabs import check_pages


class WaitingTabsTests(unittest.TestCase):
    def test_a_request_without_a_ready_signal_still_counts_as_a_visit(self):
        with workload(2) as (_, fixture):
            first, other = fixture.pages
            fixture.record_get(first)
            fixture.signal(first + "/ready")
            fixture.signal(first + "/frame?1040,612,1")
            self.assertEqual(check_pages(fixture, False), 1)
            fixture.record_get(other)
            with self.assertRaises(ValueError):
                check_pages(fixture, False)
            with self.assertRaises(ValueError):
                check_pages(fixture, True)
            fixture.signal(other + "/ready")
            self.assertEqual(check_pages(fixture, True), 2)
            fixture.signal(other + "/frame?1040,612,1")
            with self.assertRaises(ValueError):
                check_pages(fixture, True)
