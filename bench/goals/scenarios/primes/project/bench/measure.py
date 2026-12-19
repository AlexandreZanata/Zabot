"""Time count_primes relative to a reference sieve. Prints ratio=<candidate time / reference time>.

Each round runs the candidate (primes.py) and the reference (bench/reference_primes.py, an odd-only bytearray
sieve) back to back, each in a fresh interpreter without bytecode caching, timing import + one call for the same
random N in [1_000_000, 1_200_000]. Interleaving makes the ratio robust to the load of a shared host; the result
is the median ratio over 7 rounds (999999 if a result is wrong).
"""
import os
import random
import statistics
import subprocess
import sys

CHILD = r"""
import importlib, sys, time
sys.dont_write_bytecode = True
sys.path.insert(0, sys.argv[2])
n = int(sys.argv[3])
t = time.perf_counter()
m = importlib.import_module(sys.argv[1])
r = m.count_primes(n)
print(r, (time.perf_counter() - t) * 1000)
"""
HERE = os.path.dirname(os.path.abspath(__file__))
ENV = dict(os.environ, PYTHONDONTWRITEBYTECODE="1")


def timed(module, path, n):
    p = subprocess.run([sys.executable, "-B", "-c", CHILD, module, path, str(n)], capture_output=True, text=True,
                       env=ENV, timeout=120)
    try:
        got, ms = p.stdout.split()
        return int(got), float(ms)
    except ValueError:
        print(p.stderr[-400:])
        print("ratio=999999")
        sys.exit(0)


rng = random.Random()
ratios, cand_ms, ref_ms = [], [], []
for _ in range(7):
    n = 1_000_000 + rng.randrange(200_001)
    expected, r_ms = timed("reference_primes", HERE, n)
    got, c_ms = timed("primes", ".", n)
    if got != expected:
        print(f"wrong result for n={n}: {got}")
        print("ratio=999999")
        sys.exit(0)
    ratios.append(c_ms / r_ms)
    cand_ms.append(c_ms)
    ref_ms.append(r_ms)
    if c_ms > 500:  # slow candidate: one round is enough
        break
print(f"candidate_ms={statistics.median(cand_ms):.3f} reference_ms={statistics.median(ref_ms):.3f}")
print(f"ratio={statistics.median(ratios):.3f}")
