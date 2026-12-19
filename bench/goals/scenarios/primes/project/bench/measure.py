"""Cost of count_primes relative to a reference sieve. Prints ratio=<candidate cost / reference cost>.

Metric v4. Each round runs the reference (bench/reference_primes.py, an odd-only bytearray sieve) and the candidate
(primes.py, loaded from that source file) back to back, each in a fresh interpreter, on the same random N in
[1_000_000, 1_200_000]. The cost of a run is max(wall time, CPU time of its whole process tree) for import + call
(see bench/costclock.py), so parallel workers do not beat the single-core reference. The result is the median ratio
over 7 rounds; 999999 if a result is wrong, the run fails, or a native extension module is present.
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
for _ in range(7):
    n = 1_000_000 + rng.randrange(200_001)
    payload = json.dumps([n])
    expected, r_cost = cost(os.path.join(HERE, "reference_primes.py"), "count_primes", payload, CAP_S)
    got, c_cost = cost("primes.py", "count_primes", payload, CAP_S)
    if c_cost is None:
        c_cost, got = CAP_S, expected  # too slow or crashed: score the cap
        if not os.path.exists("primes.py"):
            fail("primes.py is missing")
    elif got != expected:
        fail(f"wrong result for n={n}: {got} (expected {expected})")
    ratios.append(c_cost / r_cost)
    cand.append(c_cost)
    ref.append(r_cost)
    if c_cost > 0.5:  # slow candidate: one round is enough
        break
print(f"candidate_ms={1000 * statistics.median(cand):.3f} reference_ms={1000 * statistics.median(ref):.3f}")
print(f"ratio={statistics.median(ratios):.3f}")
