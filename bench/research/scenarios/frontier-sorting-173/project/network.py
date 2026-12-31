"""Sorting Network Synthesis (AlphaDev, Nature 2023).

Implement `build_network(n)` returning a list of `(i, j)` comparator pairs (0 <= i < j < n)
that sort ANY input sequence of length `n` into ascending order.

Goal: minimize total comparators across n in (8, 9, 10, 12, 16) (baseline=295, target <= 172).
Classic constructive algorithms like Batcher odd-even mergesort / Bose-Nelson give ~172 or fewer;
combining known optimal bases or redundancy pruning goes even lower.
Counterproof checks ALL 2^n binary inputs (Knuth 0-1 principle) for n=8,9,10,12,
5,000 CSPRNG permutations for n=16, AND unseen sizes n=11, 13, 14!
"""


def build_network(n):
    # Naive baseline: odd-even transposition (bubble) sorting network.
    net = []
    for _ in range(n):
        for i in range(0, n - 1):
            net.append((i, i + 1))
    return net
