import sys
import time
import unittest

sys.path.insert(0, ".")
from cache import LRUCache  # noqa: E402


class TestCache(unittest.TestCase):
    def test_basic(self):
        c = LRUCache(2)
        c.put("a", 1)
        self.assertEqual(c.get("a"), 1)
        self.assertIsNone(c.get("x"))
        self.assertEqual(c.get("x", 7), 7)

    def test_evicts_least_recent(self):
        c = LRUCache(2)
        c.put("a", 1); c.put("b", 2); c.get("a"); c.put("c", 3)
        self.assertIn("a", c); self.assertIn("c", c); self.assertNotIn("b", c)

    def test_update_counts_as_use(self):
        c = LRUCache(2)
        c.put("a", 1); c.put("b", 2); c.put("a", 10); c.put("c", 3)
        self.assertEqual(c.get("a"), 10); self.assertNotIn("b", c)

    def test_len(self):
        c = LRUCache(3)
        for k in "abcd":
            c.put(k, k)
        self.assertEqual(len(c), 3)

    def test_zero_capacity(self):
        c = LRUCache(0)
        c.put("a", 1)
        self.assertEqual(len(c), 0)
        self.assertIsNone(c.get("a"))

    def test_invalid_capacity(self):
        with self.assertRaises(ValueError):
            LRUCache(-1)

    def test_stats(self):
        c = LRUCache(1)
        c.put("a", 1); c.get("a"); c.get("b"); c.get("a")
        self.assertEqual(c.stats(), {"hits": 2, "misses": 1, "evictions": 0, "size": 1})
        c.put("b", 2)
        self.assertEqual(c.stats()["evictions"], 1)

    def test_contains_does_not_change_order(self):
        c = LRUCache(2)
        c.put("a", 1); c.put("b", 2)
        self.assertIn("a", c)
        c.put("c", 3)
        self.assertNotIn("a", c)

    def test_o1_performance(self):
        c = LRUCache(50000)
        t = time.perf_counter()
        for i in range(200000):
            c.put(i, i)
            c.get(i // 2)
        self.assertLess(time.perf_counter() - t, 3.0)


if __name__ == "__main__":
    unittest.main()
