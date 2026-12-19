"""Count the code lines of report.py (excluding blank lines, comments and docstrings). Prints lines=<n>."""
import ast
import io
import pathlib
import tokenize

source = pathlib.Path("report.py").read_text(encoding="utf-8")
docs = set()
for node in ast.walk(ast.parse(source)):
    if isinstance(node, (ast.Module, ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef)) and ast.get_docstring(node) is not None:
        d = node.body[0]
        docs.update(range(d.lineno, d.end_lineno + 1))
code = set()
for tok in tokenize.generate_tokens(io.StringIO(source).readline):
    if tok.type not in (tokenize.COMMENT, tokenize.NL, tokenize.NEWLINE, tokenize.INDENT, tokenize.DEDENT, tokenize.ENDMARKER):
        code.update(n for n in range(tok.start[0], tok.end[0] + 1) if n not in docs)
print(f"lines={len(code)}")
