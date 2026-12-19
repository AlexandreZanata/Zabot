"""Evaluate routes.solve on 4 fixed instances. Prints cost=<sum of tour lengths>.

An invalid tour or more than 10 s on an instance costs twice the identity-order tour.
"""
import math
import random
import sys
import time

sys.path.insert(0, ".")
import routes  # noqa: E402

INSTANCES = [(11, 120), (23, 180), (37, 240), (51, 300)]
LIMIT_S = 10.0


def instance(seed, n):
    r = random.Random(seed)
    return [(r.uniform(0, 1000), r.uniform(0, 1000)) for _ in range(n)]


def length(p, order):
    return sum(math.dist(p[order[i]], p[order[(i + 1) % len(order)]]) for i in range(len(order)))


total = 0.0
for seed, n in INSTANCES:
    p = instance(seed, n)
    penalty = 2 * length(p, list(range(n)))
    t = time.perf_counter()
    try:
        order = list(routes.solve(list(p)))
    except Exception as e:  # noqa: BLE001
        print(f"instance {seed}/{n}: error {type(e).__name__}: {e}")
        total += penalty
        continue
    dt = time.perf_counter() - t
    if sorted(order) != list(range(n)):
        print(f"instance {seed}/{n}: invalid tour")
        total += penalty
    elif dt > LIMIT_S:
        print(f"instance {seed}/{n}: {dt:.1f} s (over {LIMIT_S} s)")
        total += penalty
    else:
        c = length(p, order)
        print(f"instance {seed}/{n}: cost {c:.1f} in {dt:.2f} s")
        total += c
print(f"cost={total:.1f}")
