import random
import sys
import unittest

sys.path.insert(0, ".")
import network


def apply_net(seq, net):
    a = list(seq)
    for i, j in net:
        if a[i] > a[j]:
            a[i], a[j] = a[j], a[i]
    return a


class TestNetwork(unittest.TestCase):
    def test_small_sizes(self):
        rng = random.Random(123)
        for n in (4, 6, 8):
            net = network.build_network(n)
            for i, j in net:
                self.assertTrue(0 <= i < j < n)
            for _ in range(40):
                arr = list(range(n))
                rng.shuffle(arr)
                self.assertEqual(apply_net(arr, net), sorted(arr))


if __name__ == "__main__":
    unittest.main()
