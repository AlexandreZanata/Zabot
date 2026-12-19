import pathlib
import sys
import unittest

sys.path.insert(0, ".")
from reader import read_csv  # noqa: E402


class TestReader(unittest.TestCase):
    def test_simple(self):
        self.assertEqual(read_csv("a,b,c\n1,2,3\n"), [["a", "b", "c"], ["1", "2", "3"]])

    def test_no_trailing_newline(self):
        self.assertEqual(read_csv("a,b\n1,2"), [["a", "b"], ["1", "2"]])

    def test_empty(self):
        self.assertEqual(read_csv(""), [])

    def test_empty_fields(self):
        self.assertEqual(read_csv(",a,,\n"), [["", "a", "", ""]])

    def test_quoted_comma(self):
        self.assertEqual(read_csv('name,city\n"Silva, Ana","São Paulo"\n'), [["name", "city"], ["Silva, Ana", "São Paulo"]])

    def test_escaped_quotes(self):
        self.assertEqual(read_csv('"he said ""hi"""\n'), [['he said "hi"']])

    def test_newline_inside_quotes(self):
        self.assertEqual(read_csv('a,"line 1\nline 2",c\n'), [["a", "line 1\nline 2", "c"]])

    def test_crlf(self):
        self.assertEqual(read_csv("a,b\r\n1,2\r\n"), [["a", "b"], ["1", "2"]])

    def test_malformed_quotes(self):
        with self.assertRaises(ValueError):
            read_csv('a,"no end\n')

    def test_matches_csv_module(self):
        import csv
        import io
        text = 'x,"y, z",""\n"q""",,"\nend"\r\nlast'
        self.assertEqual(read_csv(text), list(csv.reader(io.StringIO(text, newline=""))))

    def test_does_not_use_csv_module(self):
        source = pathlib.Path("reader.py").read_text(encoding="utf-8")
        self.assertNotIn("import csv", source)


if __name__ == "__main__":
    unittest.main()
