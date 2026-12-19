import sys
import unittest

sys.path.insert(0, ".")
from primes import count_primes  # noqa: E402


class TestPrimes(unittest.TestCase):
    def test_small(self):
        for n, expected in [(0, 0), (1, 0), (2, 0), (3, 1), (4, 2), (10, 4), (11, 4), (12, 5), (100, 25), (1000, 168)]:
            self.assertEqual(count_primes(n), expected, n)

    def test_larger(self):
        self.assertEqual(count_primes(10 ** 5), 9592)
        self.assertEqual(count_primes(65537), 6542)
        self.assertEqual(count_primes(65538), 6543)


if __name__ == "__main__":
    unittest.main()
