import sys
import unittest

sys.path.insert(0, ".")
from sales import summary  # noqa: E402

DATA = [
    {"date": "2026-01-03", "region": "South", "product": "coffee", "qty": 3, "price": 12.5},
    {"date": "2026-01-15", "region": "North", "product": "tea", "qty": 1, "price": 8.0},
    {"date": "2026-02-01", "region": "South", "product": "tea", "qty": 4, "price": 7.5},
    {"date": "2026-02-20", "region": "South", "product": "coffee", "qty": 2, "price": 13.0},
    {"date": "2026-02-21", "region": "East", "product": "coffee", "qty": 0, "price": 13.0},
    {"date": "2026-03-05", "region": "North", "product": "coffee", "qty": 5, "price": 12.0},
]


class TestSales(unittest.TestCase):
    def setUp(self):
        self.r = summary(DATA)

    def test_total(self):
        self.assertEqual(self.r["total"], 161.5)

    def test_by_region_sorted(self):
        self.assertEqual(list(self.r["by_region"].items()), [("South", 93.5), ("North", 68.0), ("East", 0.0)])

    def test_by_month(self):
        self.assertEqual(self.r["by_month"], {"2026-01": 45.5, "2026-02": 56.0, "2026-03": 60.0})

    def test_best_seller_by_quantity(self):
        self.assertEqual(self.r["best_seller"], {"product": "coffee", "qty": 10})

    def test_average_ticket_ignores_zero_qty(self):
        self.assertEqual(self.r["average_ticket"], 32.3)

    def test_empty(self):
        self.assertEqual(summary([]), {"total": 0.0, "by_region": {}, "by_month": {}, "best_seller": None, "average_ticket": 0.0})

    def test_does_not_mutate_input(self):
        copy = [dict(d) for d in DATA]
        summary(DATA)
        self.assertEqual(DATA, copy)

    def test_validates_fields(self):
        with self.assertRaises(ValueError):
            summary([{"date": "2026-13-01", "region": "South", "product": "x", "qty": 1, "price": 1.0}])
        with self.assertRaises(ValueError):
            summary([{"date": "2026-01-01", "region": "South", "product": "x", "qty": -1, "price": 1.0}])


if __name__ == "__main__":
    unittest.main()
