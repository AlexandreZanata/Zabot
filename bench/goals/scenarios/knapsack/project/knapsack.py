"""0/1 knapsack."""


def solve(items, capacity):
    """items: list of (weight, value). Return the chosen indices (total weight <= capacity)."""
    chosen, used = [], 0
    for i, (weight, _value) in enumerate(items):
        if used + weight <= capacity:
            chosen.append(i)
            used += weight
    return chosen
