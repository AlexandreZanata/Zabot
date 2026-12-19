import sys
import unittest

sys.path.insert(0, ".")
from pairs import count_pairs  # noqa: E402


class TestPairs(unittest.TestCase):
    def test_cases(self):
        self.assertEqual(count_pairs([], 5), 0)
        self.assertEqual(count_pairs([5], 10), 0)
        self.assertEqual(count_pairs([1, 2, 3, 4], 5), 2)
        self.assertEqual(count_pairs([2, 2, 2, 2], 4), 6)
        self.assertEqual(count_pairs([-1, 1, 0, 0], 0), 2)
        self.assertEqual(count_pairs([3, 3, 3], 7), 0)

    def test_does_not_mutate_input(self):
        xs = [3, 1, 2]
        count_pairs(xs, 3)
        self.assertEqual(xs, [3, 1, 2])


if __name__ == "__main__":
    unittest.main()
