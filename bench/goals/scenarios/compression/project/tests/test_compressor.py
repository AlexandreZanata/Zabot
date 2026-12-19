import os
import sys
import unittest

sys.path.insert(0, ".")
from compressor import compress, decompress  # noqa: E402


class TestCompressor(unittest.TestCase):
    def test_round_trip(self):
        for data in (b"", b"a", b"aaaaaaaaaaaaaaaa", bytes(range(256)) * 3, "ação é ótima".encode(), os.urandom(3000)):
            self.assertEqual(decompress(compress(data)), data)


if __name__ == "__main__":
    unittest.main()
