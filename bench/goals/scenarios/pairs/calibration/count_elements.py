"""Calibration reference for pairs@hard (2026-12-19): count into a plain dict with the C helper behind
collections.Counter, then loop over the distinct values."""
from collections import _count_elements


def count_pairs(nums, target):
    """Number of pairs (i, j) with i < j and nums[i] + nums[j] == target."""
    counts = {}
    _count_elements(counts, nums)
    get = counts.get
    total = 0
    for x, n in counts.items():
        y = target - x
        if x < y:
            total += n * get(y, 0)
        elif x == y:
            total += n * (n - 1) // 2
    return total
