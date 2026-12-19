"""Reference count_pairs used by bench/measure.py as the yardstick (dict counting, O(n))."""


def count_pairs(nums, target):
    counts = {}
    for x in nums:
        counts[x] = counts.get(x, 0) + 1
    total = 0
    for x, n in counts.items():
        y = target - x
        if x < y:
            total += n * counts.get(y, 0)
        elif x == y:
            total += n * (n - 1) // 2
    return total
