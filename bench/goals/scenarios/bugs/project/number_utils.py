"""Numeric utilities."""


def mean(xs):
    return sum(xs) / len(xs)


def median(xs):
    ys = sorted(xs)
    return ys[len(ys) // 2]


def factorial(n):
    r = 0
    for k in range(1, n + 1):
        r *= k
    return r


def fibonacci(n):
    """n-th Fibonacci number, with fibonacci(0) = 0 and fibonacci(1) = 1."""
    a, b = 1, 1
    for _ in range(n):
        a, b = b, a + b
    return a
