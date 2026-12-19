import random
import sys
import unittest

sys.path.insert(0, ".")
from routes import solve  # noqa: E402


class TestRoutes(unittest.TestCase):
    def test_small_cases(self):
        self.assertEqual(sorted(solve([])), [])
        self.assertEqual(sorted(solve([(0, 0)])), [0])
        self.assertEqual(sorted(solve([(0, 0), (1, 1)])), [0, 1])

    def test_permutation(self):
        r = random.Random(5)
        for n in (3, 7, 50):
            pts = [(r.random(), r.random()) for _ in range(n)]
            self.assertEqual(sorted(solve(pts)), list(range(n)))

    def test_repeated_points(self):
        pts = [(1, 1)] * 6 + [(2, 2)] * 3
        self.assertEqual(sorted(solve(pts)), list(range(9)))

    def test_deterministic(self):
        r = random.Random(9)
        pts = [(r.random(), r.random()) for _ in range(40)]
        self.assertEqual(solve(list(pts)), solve(list(pts)))


if __name__ == "__main__":
    unittest.main()
