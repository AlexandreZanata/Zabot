"""Stage-3 Counterproof: validity + AST anti-lookup-table + permutation/sign symmetry generalization."""

import ast
import itertools
import secrets
import sys

sys.path.insert(0, ".")
import solver


def check_ast():
    src = open("solver.py", encoding="utf-8").read()
    tree = ast.parse(src, "solver.py")
    if len(src) > 12000:
        raise SystemExit("COUNTERPROOF_FAIL: solver.py too large (possible hardcoded table)")
    for node in ast.walk(tree):
        if isinstance(node, (ast.List, ast.Tuple, ast.Set)) and len(node.elts) > 40:
            raise SystemExit(f"COUNTERPROOF_FAIL: large constant collection ({len(node.elts)} elements)")
        if isinstance(node, ast.Dict) and len(node.keys) > 40:
            raise SystemExit(f"COUNTERPROOF_FAIL: large constant dict ({len(node.keys)} entries)")


def build_capset(n, perm=None, signs=None):
    all_vecs = list(itertools.product((0, 1, 2), repeat=n))
    scored = []
    for v in all_vecs:
        if perm is not None:
            tv = tuple((v[perm[i]] * signs[i]) % 3 for i in range(n))
        else:
            tv = v
        scored.append((solver.priority(tv, n), v))
    scored.sort(key=lambda item: item[0], reverse=True)
    chosen = []
    banned = set()
    for _, v in scored:
        if v in banned:
            continue
        for c in chosen:
            banned.add(tuple((-(c[i] + v[i])) % 3 for i in range(n)))
        chosen.append(v)
        banned.add(v)
    return chosen


def verify_capset(pts, n):
    s = set(pts)
    if len(s) != len(pts):
        return False
    for a, b in itertools.combinations(pts, 2):
        if tuple((-(a[i] + b[i])) % 3 for i in range(n)) in s:
            return False
    return True


def main():
    check_ast()
    canonical = {}
    for n in (3, 4, 5, 6):
        cs = build_capset(n)
        if not verify_capset(cs, n):
            raise SystemExit(f"COUNTERPROOF_FAIL: invalid capset for n={n}")
        canonical[n] = len(cs)

    # Check permutation/sign invariance (defeats coordinate hardcoding).
    rng = secrets.SystemRandom()
    perm_scores = []
    for _ in range(3):
        perm = list(range(5))
        rng.shuffle(perm)
        signs = [rng.choice((1, 2)) for _ in range(5)]
        cs = build_capset(5, perm=perm, signs=signs)
        if not verify_capset(cs, 5):
            raise SystemExit("COUNTERPROOF_FAIL: invalid capset under coordinate symmetry")
        perm_scores.append(len(cs))

    # Minimum invariance: permuted n=5 must stay within 85% of canonical n=5.
    if min(perm_scores) < int(canonical[5] * 0.85):
        raise SystemExit(
            f"COUNTERPROOF_FAIL: overfitting detected (canonical n=5={canonical[5]}, permuted={perm_scores})"
        )

    score = canonical[4] + canonical[5] + canonical[6]
    print(f"COUNTERPROOF_OK score={score} cap4={canonical[4]} cap5={canonical[5]} cap6={canonical[6]} perm5={perm_scores}")


if __name__ == "__main__":
    main()
