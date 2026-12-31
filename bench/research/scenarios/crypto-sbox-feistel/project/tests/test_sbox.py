import sys
import unittest

sys.path.insert(0, ".")
import sbox


class TestSbox(unittest.TestCase):
    def test_bijective_256(self):
        s = sbox.build_sbox()
        self.assertEqual(len(s), 256)
        self.assertEqual(set(s), set(range(256)))


if __name__ == "__main__":
    unittest.main()
