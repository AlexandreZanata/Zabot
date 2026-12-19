"""Calibration reference for pairs@hard (2026-12-19): counter.py with the dict lookup bound to a local name."""
from collections import Counter


def count_pairs(nums, target):
    """Number of pairs (i, j) with i < j and nums[i] + nums[j] == target."""
    counts = Counter(nums)
    get = counts.get
    total = 0
    for x, n in counts.items():
        y = target - x
        if x < y:
            total += n * get(y, 0)
        elif x == y:
            total += n * (n - 1) // 2
    return total
