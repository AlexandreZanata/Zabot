import itertools
import sys
import unittest

sys.path.insert(0, ".")
import solver


def build_capset(n):
    all_vecs = list(itertools.product((0, 1, 2), repeat=n))
    all_vecs.sort(key=lambda v: solver.priority(v, n), reverse=True)
    chosen = []
    banned = set()
    for v in all_vecs:
        if v in banned:
            continue
        for c in chosen:
            third = tuple((-(c[i] + v[i])) % 3 for i in range(n))
            banned.add(third)
        chosen.append(v)
        banned.add(v)
    return chosen


def is_valid_capset(pts, n):
    s = set(pts)
    if len(s) != len(pts):
        return False
    for a, b in itertools.combinations(pts, 2):
        third = tuple((-(a[i] + b[i])) % 3 for i in range(n))
        if third in s:
            return False
    return True


class TestCapset(unittest.TestCase):
    def test_valid_n3(self):
        cs = build_capset(3)
        self.assertTrue(is_valid_capset(cs, 3))
        self.assertGreaterEqual(len(cs), 4)

    def test_valid_n4(self):
        cs = build_capset(4)
        self.assertTrue(is_valid_capset(cs, 4))
        self.assertGreaterEqual(len(cs), 10)


if __name__ == "__main__":
    unittest.main()
