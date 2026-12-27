"""Keep partial or incomparable benchmark samples out of reports."""
import unittest

from speedometer import STEPS, SUITES, VIEWPORT, validate


def sample():
    return {
        "valid": True, "suites": SUITES, "steps": STEPS * 10, "finished": STEPS * 10,
        "counts": [SUITES] * 10, "viewport": [*VIEWPORT, 1.25], "visible": True,
        "sized": True, "focused": False, "scores": [25, 27] * 5, "score": 26, "delta": .6,
    }


class SpeedometerTests(unittest.TestCase):
    def test_ten_complete_iterations(self):
        validate(sample(), 10, 1.25)

    def test_reject_hidden_or_incomplete_runs(self):
        for change in ({"visible": False}, {"sized": False}, {"valid": False}, {"focused": None},
                       {"viewport": [1040, 720, 1.5]}, {"viewport": [1040, 704, 1.25]},
                       {"counts": [SUITES] * 9}, {"finished": STEPS * 10 - 1}):
            with self.subTest(change=change), self.assertRaises(ValueError):
                validate({**sample(), **change}, 10, 1.25)

    def test_reject_invalid_scores(self):
        for change in ({"scores": [26] * 9}, {"score": 25}, {"score": float("nan")},
                       {"delta": 0}, {"scores": [True] * 10}):
            with self.subTest(change=change), self.assertRaises(ValueError):
                validate({**sample(), **change}, 10, 1.25)


if __name__ == "__main__":
    unittest.main()
