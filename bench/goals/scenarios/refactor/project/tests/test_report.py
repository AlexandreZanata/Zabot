import sys
import unittest

sys.path.insert(0, ".")
from report import build  # noqa: E402

CLASS = [{"name": "Ana", "grades": [8, 9, 10]}, {"name": "Bia", "grades": [5, 6]}, {"name": "Caio", "grades": [2, 4.5]},
         {"name": "Davi", "grades": []}, {"name": "Eva", "grades": [7]}]
EXPECTED = """GRADE REPORT
============
Ana: average 9.0 (passed)
Bia: average 5.5 (make-up exam)
Caio: average 3.2 (failed)
Davi: average 0.0 (failed)
Eva: average 7.0 (passed)
------------
Passed (2): Ana, Eva
Make-up exam (1): Bia
Failed (2): Caio, Davi
Overall average: 6.4"""


class TestReport(unittest.TestCase):
    def test_class(self):
        self.assertEqual(build(CLASS), EXPECTED)

    def test_empty(self):
        self.assertEqual(build([]), "GRADE REPORT\n============\n------------\nPassed (0): none\n"
                                    "Make-up exam (0): none\nFailed (0): none\nOverall average: 0.0")

    def test_rounding(self):
        self.assertIn("Zé: average 6.7 (make-up exam)", build([{"name": "Zé", "grades": [6.65, 6.75]}]))


if __name__ == "__main__":
    unittest.main()
