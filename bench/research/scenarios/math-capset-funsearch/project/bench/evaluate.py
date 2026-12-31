import itertools
import sys

sys.path.insert(0, ".")
import solver


def build_capset(n):
    all_vecs = list(itertools.product((0, 1, 2), repeat=n))
    scored = [(solver.priority(v, n), v) for v in all_vecs]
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
    sizes = {}
    for n in (4, 5, 6):
        cs = build_capset(n)
        if not verify_capset(cs, n):
            print(f"ERROR invalid capset for n={n}", file=sys.stderr)
            return 1
        sizes[n] = len(cs)
    total = sum(sizes.values())
    print(f"cap4={sizes[4]} cap5={sizes[5]} cap6={sizes[6]} score={total}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
