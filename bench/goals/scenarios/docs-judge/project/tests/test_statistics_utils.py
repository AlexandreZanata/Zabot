import doctest
import sys
import unittest

sys.path.insert(0, ".")
import statistics_utils  # noqa: E402
from statistics_utils import mean, percentile, std_dev, variance, zscores  # noqa: E402


class TestBehaviour(unittest.TestCase):
    def test_values(self):
        self.assertEqual(mean([1, 2, 3]), 2)
        self.assertAlmostEqual(variance([1, 2, 3, 4]), 1.6666666666666667)
        self.assertAlmostEqual(variance([1, 2, 3, 4], sample=False), 1.25)
        self.assertAlmostEqual(std_dev([2, 4, 4, 4, 5, 5, 7, 9], sample=False), 2.0)
        self.assertEqual(percentile([1, 2, 3, 4], 50), 2.5)
        self.assertAlmostEqual(sum(zscores([1, 2, 3])), 0.0)

    def test_errors(self):
        for f, args in [(mean, ([],)), (variance, ([1],)), (percentile, ([1], 101))]:
            with self.assertRaises(ValueError):
                f(*args)

    def test_doctests_pass(self):
        r = doctest.testmod(statistics_utils)
        self.assertEqual(r.failed, 0)


if __name__ == "__main__":
    unittest.main()
