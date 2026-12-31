import sys
import unittest

sys.path.insert(0, ".")
import solver


def multiply_using_factors(A, B, U, V, W):
    a = [A[r][c] for r in range(3) for c in range(3)]
    b = [B[r][c] for r in range(3) for c in range(3)]
    R = len(U[0])
    m = []
    for r in range(R):
        sa = sum(U[i][r] * a[i] for i in range(9))
        sb = sum(V[j][r] * b[j] for j in range(9))
        m.append(sa * sb)
    c = [sum(W[k][r] * m[r] for r in range(R)) for k in range(9)]
    return [[c[i * 3 + j] for j in range(3)] for i in range(3)]


def matmul_ref(A, B):
    return [[sum(A[i][k] * B[k][j] for k in range(3)) for j in range(3)] for i in range(3)]


class TestMatmul(unittest.TestCase):
    def test_shapes_and_integers(self):
        U, V, W = solver.get_factors()
        self.assertEqual(len(U), 9)
        self.assertEqual(len(V), 9)
        self.assertEqual(len(W), 9)
        R = len(U[0])
        self.assertGreaterEqual(R, 1)
        for M in (U, V, W):
            for row in M:
                self.assertEqual(len(row), R)
                for val in row:
                    self.assertIsInstance(val, int)
                    self.assertNotIsInstance(val, bool)

    def test_sample_products(self):
        U, V, W = solver.get_factors()
        samples = [
            ([[1, 2, 3], [4, 5, 6], [7, 8, 9]], [[9, 8, 7], [6, 5, 4], [3, 2, 1]]),
            ([[1, -2, 0], [3, 1, -1], [0, 4, 2]], [[2, 0, -3], [1, 5, 1], [-2, 1, 4]]),
        ]
        for A, B in samples:
            self.assertEqual(multiply_using_factors(A, B, U, V, W), matmul_ref(A, B))


if __name__ == "__main__":
    unittest.main()
