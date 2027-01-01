"""Pairing rules for counterbalanced goal experiments. No agents or disk fixtures."""

from pathlib import Path
import runpy
import unittest

compare = runpy.run_path(str(Path(__file__).resolve().parents[2] / "bench/goals/compare_adaptive.py"))
pairs = compare["pairs"]


def row(size, **fields):
    data = dict(team=size, eligible=True, block=1, author="a", input_id="five-inputs",
                status="limit_reached", started=1, deadline=1_500_001, scores=[100] * 5,
                usage={"total_tokens": 100}, first_kept_s=80, failed_turns=1, progress=[{"seconds": 80}])
    return dict(data, **fields)


class AdaptiveComparison(unittest.TestCase):
    def test_blocks(self):
        for changed in (dict(block=2), dict(input_id="other"), dict(eligible=False),
                        dict(author="b"), dict(deadline=2), dict(status="stopped")):
            self.assertEqual(pairs([row("adaptive")], [row(1, **changed)]), [])
        with self.assertRaises(ValueError):
            pairs([row("adaptive")], [row(1), row(1)])
        with self.assertRaises(ValueError):
            pairs([row("adaptive")], [row(1, scores=[100] * 4)])

    def test_ratios(self):
        team = row("adaptive", scores=[110, 110, 110, 80, 90], first_kept_s=30,
                   progress=[{"seconds": 30}, {"seconds": 301}], usage={"total_tokens": 150})
        matches = pairs([team], [row(i) for i in (1, 3, 5, 10)])
        self.assertEqual(len(matches), 4)
        for pair in matches:
            self.assertAlmostEqual(pair["speed"], 1.1)
            self.assertEqual(pair["progress_delta"], [0, 1, 1, 1, 1])
            self.assertEqual(pair["first_delta_s"], -50)
            self.assertEqual(pair["tokens"], 1.5)
        self.assertIn("+10.00%", "\n".join(compare["summary"](matches)))

    def test_missing_data(self):
        control = row(3, first_kept_s=None, progress=[], usage={"total_tokens": 20, "unmetered_turns": 1})
        pair, = pairs([row("adaptive")], [control])
        self.assertIsNone(pair["first_delta_s"])
        self.assertIsNone(pair["tokens"])


if __name__ == "__main__":
    unittest.main()
