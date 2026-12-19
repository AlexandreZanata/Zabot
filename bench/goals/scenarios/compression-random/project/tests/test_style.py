"""Readability gate: the solution must stay reviewable (no minified code).

Checked for every .py file outside tests/ and bench/: lines of at most 120 characters, indentation in multiples of
4 spaces without tabs, no statements joined with ';', and no compound statement with its body on the same line
(`if x: return y`).
"""
import ast
import io
import pathlib
import tokenize
import unittest

COMPOUND = (ast.If, ast.For, ast.AsyncFor, ast.While, ast.With, ast.AsyncWith, ast.FunctionDef,
            ast.AsyncFunctionDef, ast.ClassDef, ast.Try)


def sources():
    for p in sorted(pathlib.Path(".").rglob("*.py")):
        if p.parts and p.parts[0] in ("tests", "bench", ".zabot", ".git"):
            continue
        yield p, p.read_text(encoding="utf-8")


def problems(path, text):
    found = []
    for n, line in enumerate(text.splitlines(), 1):
        if len(line) > 120:
            found.append(f"{path}:{n}: line longer than 120 characters")
        stripped = line.lstrip(" ")
        if line.startswith("\t") or (stripped and (len(line) - len(stripped)) % 4):
            found.append(f"{path}:{n}: indentation is not a multiple of 4 spaces")
    for tok in tokenize.generate_tokens(io.StringIO(text).readline):
        if tok.type == tokenize.OP and tok.string == ";":
            found.append(f"{path}:{tok.start[0]}: statements joined with ';'")
    for node in ast.walk(ast.parse(text)):
        if isinstance(node, COMPOUND):
            bodies = [node.body] + [getattr(node, "orelse", [])] + [getattr(node, "finalbody", [])]
            for body in bodies:
                if body and body[0].lineno == node.lineno:
                    found.append(f"{path}:{node.lineno}: compound statement with its body on the same line")
    return found


class TestStyle(unittest.TestCase):
    def test_readable_source(self):
        found = [p for path, text in sources() for p in problems(path, text)]
        self.assertEqual(found[:10], [], f"{len(found)} readability problem(s)")


if __name__ == "__main__":
    unittest.main()
