"""Time count_pairs relative to a reference implementation. Prints ratio=<candidate time / reference time>.

Each round runs the candidate (pairs.py) and the reference (bench/reference_pairs.py) back to back, each in a
fresh interpreter without bytecode caching, timing import + one call on the same random input. Interleaving makes
the ratio robust to the load of a shared host; the result is the median ratio over all rounds and inputs
(999999 if a result is wrong).
"""
import json
import os
import random
import statistics
import subprocess
import sys

CHILD = r"""
import importlib, json, sys, time
sys.dont_write_bytecode = True
sys.path.insert(0, sys.argv[2])
nums, target = json.loads(sys.stdin.read())
t = time.perf_counter()
m = importlib.import_module(sys.argv[1])
r = m.count_pairs(nums, target)
print(r, (time.perf_counter() - t) * 1000)
"""
HERE = os.path.dirname(os.path.abspath(__file__))
ENV = dict(os.environ, PYTHONDONTWRITEBYTECODE="1")


CAP_MS = 20_000  # a candidate slower than this (e.g. the quadratic baseline) is scored as if it took CAP_MS


def timed(module, path, payload):
    try:
        p = subprocess.run([sys.executable, "-B", "-c", CHILD, module, path], input=payload, capture_output=True,
                           text=True, env=ENV, timeout=CAP_MS / 1000 + 5)
    except subprocess.TimeoutExpired:
        return None, float(CAP_MS)
    try:
        got, ms = p.stdout.split()
        return int(got), float(ms)
    except ValueError:
        print(p.stderr[-400:])
        print("ratio=999999")
        sys.exit(0)


rng = random.Random()
ratios, cand_ms, ref_ms = [], [], []
for n, spread in [(200_000, 1000), (200_000, 50), (150_000, 10 ** 6)]:
    nums = [rng.randint(-spread, spread) for _ in range(n)]
    target = rng.randint(-spread, spread)
    payload = json.dumps([nums, target])
    for _ in range(5):
        expected, r_ms = timed("reference_pairs", HERE, payload)
        got, c_ms = timed("pairs", ".", payload)
        if got is None:  # over the cap: score the cap and stop measuring this candidate
            ratios.append(c_ms / r_ms)
            cand_ms.append(c_ms)
            ref_ms.append(r_ms)
            break
        if got != expected:
            print(f"wrong result: {got} (expected {expected})")
            print("ratio=999999")
            sys.exit(0)
        ratios.append(c_ms / r_ms)
        cand_ms.append(c_ms)
        ref_ms.append(r_ms)
        if c_ms > 2000:  # slow candidate: one round per input is enough
            break
    if cand_ms and cand_ms[-1] >= CAP_MS:
        break
print(f"candidate_ms={statistics.median(cand_ms):.3f} reference_ms={statistics.median(ref_ms):.3f}")
print(f"ratio={statistics.median(ratios):.3f}")
