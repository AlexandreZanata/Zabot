import random
import sys

sys.path.insert(0, ".")
import network

EVAL_SIZES = (8, 9, 10, 12, 16)


def apply_net(seq, net):
    a = list(seq)
    for i, j in net:
        if a[i] > a[j]:
            a[i], a[j] = a[j], a[i]
    return a


def main():
    total = 0
    rng = random.Random(7)
    for n in EVAL_SIZES:
        net = network.build_network(n)
        for i, j in net:
            if not (isinstance(i, int) and isinstance(j, int) and 0 <= i < j < n):
                print(f"ERROR invalid comparator {(i, j)} for n={n}", file=sys.stderr)
                return 1
        for _ in range(60):
            arr = [rng.randint(0, 100) for _ in range(n)]
            if apply_net(arr, net) != sorted(arr):
                print(f"ERROR failed to sort n={n}", file=sys.stderr)
                return 1
        total += len(net)
    print(f"comparators={total}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
