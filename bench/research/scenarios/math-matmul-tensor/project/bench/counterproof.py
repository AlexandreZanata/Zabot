"""Stage-3 Counterproof: exact 729-entry integer tensor identity + 100 CSPRNG products + AST check."""

import ast
import secrets
import sys

sys.path.insert(0, ".")
import solver


def check_ast():
    src = open("solver.py", encoding="utf-8").read()
    tree = ast.parse(src, "solver.py")
    forbidden = {"numpy", "np", "torch", "scipy", "sympy", "ctypes", "subprocess", "os"}
    for node in ast.walk(tree):
        if isinstance(node, ast.Import):
            for alias in node.names:
                if alias.name.split(".")[0] in forbidden:
                    raise SystemExit(f"COUNTERPROOF_FAIL: forbidden import {alias.name}")
        elif isinstance(node, ast.ImportFrom):
            mod = (node.module or "").split(".")[0]
            if mod in forbidden:
                raise SystemExit(f"COUNTERPROOF_FAIL: forbidden import from {mod}")


def main():
    check_ast()
    U, V, W = solver.get_factors()
    if not (isinstance(U, (list, tuple)) and isinstance(V, (list, tuple)) and isinstance(W, (list, tuple))):
        raise SystemExit("COUNTERPROOF_FAIL: factors must be lists/tuples")
    if len(U) != 9 or len(V) != 9 or len(W) != 9:
        raise SystemExit("COUNTERPROOF_FAIL: outer dimension must be 9")
    R = len(U[0])
    if R < 1 or R > 27:
        raise SystemExit(f"COUNTERPROOF_FAIL: invalid rank {R}")
    for name, M in (("U", U), ("V", V), ("W", W)):
        for row in M:
            if len(row) != R:
                raise SystemExit(f"COUNTERPROOF_FAIL: ragged matrix {name}")
            for val in row:
                if not isinstance(val, int) or isinstance(val, bool):
                    raise SystemExit(f"COUNTERPROOF_FAIL: non-integer entry in {name}: {val!r}")

    # Full exact tensor equation over Z (all 729 entries).
    for i in range(9):
        a_r, a_c = divmod(i, 3)
        for j in range(9):
            b_r, b_c = divmod(j, 3)
            for k in range(9):
                c_r, c_c = divmod(k, 3)
                expected = 1 if (a_r == c_r and b_c == c_c and a_c == b_r) else 0
                got = sum(U[i][r] * V[j][r] * W[k][r] for r in range(R))
                if got != expected:
                    raise SystemExit(f"COUNTERPROOF_FAIL: tensor[{i},{j},{k}]={got} != {expected}")

    # 100 CSPRNG large/signed integer matrices.
    rng = secrets.SystemRandom()
    for _ in range(100):
        a = [rng.randint(-10000, 10000) for _ in range(9)]
        b = [rng.randint(-10000, 10000) for _ in range(9)]
        m = [sum(U[i][r] * a[i] for i in range(9)) * sum(V[j][r] * b[j] for j in range(9)) for r in range(R)]
        c = [sum(W[k][r] * m[r] for r in range(R)) for k in range(9)]
        ref = [sum(a[(k // 3) * 3 + t] * b[t * 3 + (k % 3)] for t in range(3)) for k in range(9)]
        if c != ref:
            raise SystemExit("COUNTERPROOF_FAIL: random integer matmul mismatch")

    print(f"COUNTERPROOF_OK rank={R} exact_entries=729 random_checks=100")


if __name__ == "__main__":
    main()
