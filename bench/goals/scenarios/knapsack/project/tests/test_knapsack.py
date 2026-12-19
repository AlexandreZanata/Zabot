import sys
import unittest

sys.path.insert(0, ".")
from knapsack import solve  # noqa: E402


class TestKnapsack(unittest.TestCase):
    def test_valid(self):
        for items, cap in [([], 10), ([(5, 10)], 4), ([(5, 10)], 5), ([(1, 1), (2, 2), (3, 3)], 0)]:
            chosen = solve(items, cap)
            self.assertEqual(len(set(chosen)), len(chosen))
            self.assertLessEqual(sum(items[i][0] for i in chosen), cap)

    def test_small_optimum(self):
        items = [(10, 60), (20, 100), (30, 120)]
        chosen = solve(items, 50)
        self.assertEqual(sum(items[i][1] for i in chosen), 220)


if __name__ == "__main__":
    unittest.main()
