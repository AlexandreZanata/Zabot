import sys

sys.path.insert(0, ".")
import solver


def main():
    U, V, W = solver.get_factors()
    if len(U) != 9 or len(V) != 9 or len(W) != 9:
        print("rank=999")
        return 1
    R = len(U[0])
    # Exact tensor identity check on all 3^6 = 729 entries:
    # sum_r U[i][r] * V[j][r] * W[k][r] == T[i, j, k]
    for i in range(9):
        a_r, a_c = divmod(i, 3)
        for j in range(9):
            b_r, b_c = divmod(j, 3)
            for k in range(9):
                c_r, c_c = divmod(k, 3)
                expected = 1 if (a_r == c_r and b_c == c_c and a_c == b_r) else 0
                got = sum(U[i][r] * V[j][r] * W[k][r] for r in range(R))
                if got != expected:
                    print(f"ERROR tensor mismatch at ({i},{j},{k}): got {got} expected {expected}", file=sys.stderr)
                    return 1
    print(f"rank={R}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
