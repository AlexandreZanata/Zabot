"""Evaluate knapsack.solve on 4 fixed instances. Prints value=<sum of values> (higher is better).

An invalid solution (repeated/out-of-range index, overweight) or more than 5 s scores 0 on that instance.
"""
import random
import sys
import time

sys.path.insert(0, ".")
import knapsack  # noqa: E402

total = 0
for seed, n in [(3, 80), (5, 120), (8, 160), (13, 200)]:
    r = random.Random(seed)
    items = []
    for _ in range(n):
        weight = r.randint(5, 100)
        items.append((weight, max(1, weight + r.randint(-20, 30))))
    cap = int(sum(w for w, _ in items) * 0.37)
    t = time.perf_counter()
    try:
        chosen = list(knapsack.solve(list(items), cap))
    except Exception as e:  # noqa: BLE001
        print(f"instance {seed}: error {type(e).__name__}")
        continue
    dt = time.perf_counter() - t
    ok = len(set(chosen)) == len(chosen) and all(isinstance(i, int) and 0 <= i < n for i in chosen)
    weight = sum(items[i][0] for i in chosen) if ok else 0
    if not ok or weight > cap or dt > 5:
        print(f"instance {seed}: invalid or slow ({dt:.2f} s)")
        continue
    v = sum(items[i][1] for i in chosen)
    print(f"instance {seed}: value {v} weight {weight}/{cap} in {dt:.2f} s")
    total += v
print(f"value={total}")
