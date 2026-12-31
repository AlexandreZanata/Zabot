import sys

sys.path.insert(0, ".")
import sbox


def nonlinearity(S):
    max_abs = 0
    for b in range(1, 256):
        # Fast Walsh-Hadamard transform of (-1)^(popcount(b & S[x]))
        w = [1 if ((b & S[x]).bit_count() & 1) == 0 else -1 for x in range(256)]
        h = 1
        while h < 256:
            step = h << 1
            for i in range(0, 256, step):
                for j in range(i, i + h):
                    u, v = w[j], w[j + h]
                    w[j] = u + v
                    w[j + h] = u - v
            h = step
        for a in range(1, 256):
            val = abs(w[a])
            if val > max_abs:
                max_abs = val
    return 128 - (max_abs // 2)


def max_du(S):
    worst = 0
    for dx in range(1, 256):
        counts = [0] * 256
        for x in range(256):
            dy = S[x] ^ S[x ^ dx]
            counts[dy] += 1
        m = max(counts)
        if m > worst:
            worst = m
    return worst


def main():
    S = sbox.build_sbox()
    if len(S) != 256 or set(S) != set(range(256)):
        print("score=-999")
        return 1
    nl = nonlinearity(S)
    du = max_du(S)
    fixed = sum(1 for i, v in enumerate(S) if v == i)
    score = nl - 2 * du - 4 * fixed
    print(f"nl={nl} du={du} fixed={fixed} score={score}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
