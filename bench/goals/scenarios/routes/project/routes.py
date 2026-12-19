"""Heuristic for the travelling salesman problem (closed tour)."""


def solve(points):
    """Take a list of (x, y) and return the visiting order (a permutation of 0..n-1)."""
    return list(range(len(points)))
