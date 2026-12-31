"""FunSearch-style cap-set construction in F_3^n.

A cap set in F_3^n is a subset of {0, 1, 2}^n containing no three distinct vectors
x, y, z such that x + y + z == 0 (mod 3) in every coordinate.

Improve `priority(el, n)` (or the greedy scoring rule) so that the greedy builder
finds larger cap sets across n=4, 5, 6 (maximize cap4 + cap5 + cap6, target >= 170).
Do NOT hardcode sets or lookup tables of vectors.
"""


def priority(el, n):
    # Naive baseline: prefer vectors with more zeros, tie-break by smaller sum.
    return (el.count(0), -sum(el))
