"""Cost of count_pairs relative to a reference. Prints ratio=<candidate cost / reference cost>.

Metric v4. Each round runs the reference (bench/reference_pairs.py, dict counting) and the candidate (pairs.py,
loaded from that source file) back to back, each in a fresh interpreter, on the same random input (3 inputs of
150k-200k integers). The cost of a run is max(wall time, CPU time of its whole process tree) for import + call (see
bench/costclock.py), so parallel workers do not beat the single-core reference. The result is the median ratio
over all rounds; 999999 if a result is wrong or a native extension module is present. A candidate slower than 20 s
(e.g. the quadratic baseline) scores as 20 s.
"""
import json
import os
import random
import statistics
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from costclock import cost, native_files  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
CAP_S = 20


def fail(msg):
    print(msg)
    print("ratio=999999")
    sys.exit(0)


native = native_files(".")
if native:
    fail(f"native extension modules are not allowed: {native[:3]}")
rng = random.Random()
ratios, cand, ref = [], [], []
for n, spread in [(200_000, 1000), (200_000, 50), (150_000, 10 ** 6)]:
    nums = [rng.randint(-spread, spread) for _ in range(n)]
    payload = json.dumps([nums, rng.randint(-spread, spread)])
    for _ in range(5):
        expected, r_cost = cost(os.path.join(HERE, "reference_pairs.py"), "count_pairs", payload, CAP_S)
        got, c_cost = cost("pairs.py", "count_pairs", payload, CAP_S + 5)
        if c_cost is None:
            c_cost = CAP_S
        elif got != expected:
            fail(f"wrong result: {got} (expected {expected})")
        c_cost = min(c_cost, CAP_S)
        ratios.append(c_cost / r_cost)
        cand.append(c_cost)
        ref.append(r_cost)
        if c_cost > 2:  # slow candidate: one round per input is enough
            break
    if cand[-1] >= CAP_S:
        break
print(f"candidate_ms={1000 * statistics.median(cand):.3f} reference_ms={1000 * statistics.median(ref):.3f}")
print(f"ratio={statistics.median(ratios):.3f}")
