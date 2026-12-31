"""Naive 3x3 matrix multiplication bilinear decomposition (rank 27).

Goal (AlphaTensor / AlphaEvolve):
Return integer factor matrices (U, V, W), each of shape (9, R), such that for every
3x3 matrices A and B (flattened row-major as length-9 vectors a, b):
    C[k] = sum_{r=0}^{R-1} W[k][r] * (sum_{i=0}^{8} U[i][r] * a[i]) * (sum_{j=0}^{8} V[j][r] * b[j])
where C = A @ B flattened row-major. Minimize the rank R (target: R <= 23, e.g. Laderman 1976).
"""


def get_factors():
    # Naive schoolbook rank-27 decomposition: C[r, c] = sum_k A[r, k] * B[k, c]
    U = [[0] * 27 for _ in range(9)]
    V = [[0] * 27 for _ in range(9)]
    W = [[0] * 27 for _ in range(9)]
    idx = 0
    for r in range(3):
        for c in range(3):
            for k in range(3):
                U[r * 3 + k][idx] = 1
                V[k * 3 + c][idx] = 1
                W[r * 3 + c][idx] = 1
                idx += 1
    return U, V, W
