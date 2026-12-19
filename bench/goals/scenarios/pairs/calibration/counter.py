"""Calibration reference for pairs@hard (2026-12-19): count with collections.Counter, then loop over the
distinct values. Written like the Counter-based solutions of rounds 1 and 2, whose diffs were not kept."""
from collections import Counter


def count_pairs(nums, target):
    """Number of pairs (i, j) with i < j and nums[i] + nums[j] == target."""
    counts = Counter(nums)
    total = 0
    for x, n in counts.items():
        y = target - x
        if x < y:
            total += n * counts.get(y, 0)
        elif x == y:
            total += n * (n - 1) // 2
    return total
