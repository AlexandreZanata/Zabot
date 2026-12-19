"""Reference count_primes used by bench/measure.py as the yardstick (odd-only bytearray sieve)."""
from math import isqrt


def count_primes(n):
    if n < 3:
        return 0
    size = n // 2
    sieve = bytearray([1]) * size
    sieve[0] = 0
    for i in range(1, (isqrt(n - 1) - 1) // 2 + 1):
        if sieve[i]:
            p = 2 * i + 1
            start = p * p // 2
            sieve[start::p] = bytes(len(range(start, size, p)))
    return sieve.count(1) + 1
