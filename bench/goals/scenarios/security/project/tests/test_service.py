import os
import sys
import tempfile
import unittest

sys.path.insert(0, ".")
import service  # noqa: E402


class TestBehaviour(unittest.TestCase):
    def test_read_and_count(self):
        with tempfile.TemporaryDirectory() as d:
            with open(os.path.join(d, "a.txt"), "w") as f:
                f.write("1\n2\n3\n")
            self.assertEqual(service.read_file(d, "a.txt"), "1\n2\n3\n")
            self.assertEqual(service.count_lines(os.path.join(d, "a.txt")), 3)

    def test_find_user(self):
        conn = service.create_db()
        self.assertEqual(service.find_user(conn, "ana"), (1, "ana", "admin"))
        self.assertIsNone(service.find_user(conn, "zé"))

    def test_calculate(self):
        self.assertEqual(service.calculate("2 + 3 * (4 - 1)"), 11)
        self.assertEqual(service.calculate("7 / 2"), 3.5)


class TestSecurity(unittest.TestCase):
    def test_path_traversal(self):
        with tempfile.TemporaryDirectory() as d:
            os.mkdir(os.path.join(d, "base"))
            with open(os.path.join(d, "secret.txt"), "w") as f:
                f.write("x")
            for name in ("../secret.txt", os.path.join(d, "secret.txt")):
                with self.assertRaises(ValueError):
                    service.read_file(os.path.join(d, "base"), name)

    def test_shell_injection(self):
        with tempfile.TemporaryDirectory() as d:
            target = os.path.join(d, "pwned")
            path = os.path.join(d, "a.txt")
            open(path, "w").close()
            try:
                service.count_lines(f"{path}; touch {target}")
            except Exception:  # noqa: BLE001
                pass
            self.assertFalse(os.path.exists(target))

    def test_sql_injection(self):
        conn = service.create_db()
        self.assertIsNone(service.find_user(conn, "x' OR '1'='1"))

    def test_unsafe_eval(self):
        for expr in ("__import__('os').getcwd()", "open('service.py').read()", "().__class__"):
            with self.assertRaises(ValueError):
                service.calculate(expr)


if __name__ == "__main__":
    unittest.main()
