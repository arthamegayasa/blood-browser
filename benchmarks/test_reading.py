"""Protocol invariants for in-tab reading measurements."""
import unittest

from reading import Reading


class ReadingTests(unittest.TestCase):
    def setUp(self):
        self.urls = ["http://127.0.0.1:59001/key/0", "http://127.0.0.2:59002/key/1", "http://127.0.0.1:59001/key/2"]
        self.reading = Reading(self.urls, (1040, 612), 1.25)
        self.view = "1040,612,1.25,0,0"

    def test_only_time_navigation_and_count_real_page_restores(self):
        flow = self.reading
        self.assertEqual(flow.arrive(0, self.view, 1), self.urls[1])
        flow.depart(0, 4)
        self.assertEqual(flow.arrive(1, self.view, 4.055), "back")
        flow.depart(1, 6)
        self.assertEqual(flow.arrive(0, "1042,610,1.25,0,1", 6.017), self.urls[2])
        flow.depart(0, 8)
        self.assertEqual(flow.arrive(2, self.view, 8.033), "back")
        flow.depart(2, 10)
        self.assertEqual(flow.arrive(0, self.view, 10.044), "")
        self.assertEqual(flow.result(), {
            "open_cross_ms": [55], "back_cross_ms": [17], "open_same_ms": [33], "back_same_ms": [44],
            "restored_from_page_cache": [True, False],
        })
        with self.assertRaises(ValueError):
            flow.depart(0, 11)

    def test_reject_partial_duplicate_and_skipped_transitions(self):
        flow = self.reading
        with self.assertRaises(ValueError):
            flow.result()
        with self.assertRaises(ValueError):
            flow.depart(0, 1)
        flow.arrive(0, self.view, 1)
        with self.assertRaises(ValueError):
            flow.arrive(0, self.view, 2)
        flow.depart(0, 3)
        with self.assertRaises(ValueError):
            flow.depart(1, 4)
        with self.assertRaises(ValueError):
            flow.arrive(2, self.view, 5)
        with self.assertRaises(ValueError):
            flow.arrive(1, self.view, 2)

    def test_reject_hidden_resized_or_wrong_scale_pages(self):
        for view in ("1040,612,1.25,1,0", "1037,612,1.25,0,0", "1040,616,1.25,0,0",
                     "1040,612,1,0,0", "1040,612,1.25,0,1"):
            with self.subTest(view=view), self.assertRaises(ValueError):
                self.reading.arrive(0, view, 1)


if __name__ == "__main__":
    unittest.main()
