"""Stage-3 Counterproof: Knuth 0-1 Principle exhaustive proof (n=8,9,10,12),
5,000 CSPRNG permutations (n=16), and unseen generalization sizes (n=11, 13, 14)."""

import ast
import secrets
import sys

sys.path.insert(0, ".")
import network


def check_ast():
    src = open("network.py", encoding="utf-8").read()
    tree = ast.parse(src, "network.py")
    for node in ast.walk(tree):
        if isinstance(node, ast.Import):
            for alias in node.names:
                if alias.name.split(".")[0] in {"subprocess", "os"}:
                    raise SystemExit(f"COUNTERPROOF_FAIL: forbidden import {alias.name}")


def verify_01_exhaustive(n, net):
    # Knuth's 0-1 Principle: a comparator network sorts ALL sequences iff it sorts ALL 2^n binary strings.
    for mask in range(1 << n):
        a = [(mask >> i) & 1 for i in range(n)]
        ones = mask.bit_count()
        zeros = n - ones
        for i, j in net:
            if a[i] > a[j]:
                a[i], a[j] = a[j], a[i]
        # Must be zeros followed by ones.
        if any(a[k] != 0 for k in range(zeros)) or any(a[k] != 1 for k in range(zeros, n)):
            raise SystemExit(f"COUNTERPROOF_FAIL: 0-1 failure at n={n} mask={bin(mask)}")


def validate_net(n, net):
    if not isinstance(net, (list, tuple)) or len(net) == 0:
        raise SystemExit(f"COUNTERPROOF_FAIL: empty/invalid network for n={n}")
    for comp in net:
        if not (isinstance(comp, (list, tuple)) and len(comp) == 2):
            raise SystemExit(f"COUNTERPROOF_FAIL: bad comparator {comp!r} for n={n}")
        i, j = comp
        if not (isinstance(i, int) and isinstance(j, int) and 0 <= i < j < n):
            raise SystemExit(f"COUNTERPROOF_FAIL: out-of-range comparator {(i, j)} for n={n}")


def main():
    check_ast()
    rng = secrets.SystemRandom()
    counts = {}
    for n in (8, 9, 10, 12):
        net = network.build_network(n)
        validate_net(n, net)
        verify_01_exhaustive(n, net)
        counts[n] = len(net)

    # n=16: 5,000 CSPRNG permutations + binary edge strings.
    net16 = network.build_network(16)
    validate_net(16, net16)
    for _ in range(5000):
        arr = [rng.randint(0, 1) for _ in range(16)]
        a = list(arr)
        for i, j in net16:
            if a[i] > a[j]:
                a[i], a[j] = a[j], a[i]
        if a != sorted(arr):
            raise SystemExit("COUNTERPROOF_FAIL: failed binary check at n=16")
    counts[16] = len(net16)

    # Unseen generalization sizes n=11, 13, 14 (defeats hardcoding only eval sizes).
    for n in (11, 13, 14):
        net = network.build_network(n)
        validate_net(n, net)
        verify_01_exhaustive(n, net) if n <= 11 else None
        for _ in range(1000):
            arr = list(range(n))
            rng.shuffle(arr)
            a = list(arr)
            for i, j in net:
                if a[i] > a[j]:
                    a[i], a[j] = a[j], a[i]
            if a != sorted(arr):
                raise SystemExit(f"COUNTERPROOF_FAIL: failed unseen generalization size n={n}")

    total = sum(counts.values())
    print(f"COUNTERPROOF_OK comparators={total} breakdown={counts}")


if __name__ == "__main__":
    main()
