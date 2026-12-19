"""Run the test suite and print failures=<failures + errors> (each test counts 1)."""
import io
import sys
import unittest

sys.path.insert(0, ".")
suite = unittest.defaultTestLoader.discover("tests")
r = unittest.TextTestRunner(stream=io.StringIO(), verbosity=0).run(suite)
for t, _ in r.failures + r.errors:
    print("failed:", t.id())
print(f"tests={r.testsRun}")
print(f"failures={len(r.failures) + len(r.errors)}")
