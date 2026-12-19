import math


def mean(xs):
    if not xs:
        raise ValueError("empty list")
    return sum(xs) / len(xs)


def variance(xs, sample=True):
    if len(xs) < 2:
        raise ValueError("needs at least 2 values")
    m = mean(xs)
    return sum((x - m) ** 2 for x in xs) / (len(xs) - (1 if sample else 0))


def std_dev(xs, sample=True):
    return math.sqrt(variance(xs, sample))


def percentile(xs, p):
    if not xs or not 0 <= p <= 100:
        raise ValueError("invalid input")
    ys = sorted(xs)
    k = (len(ys) - 1) * p / 100
    f, c = math.floor(k), math.ceil(k)
    return ys[f] if f == c else ys[f] + (ys[c] - ys[f]) * (k - f)


def zscores(xs):
    m, s = mean(xs), std_dev(xs)
    return [(x - m) / s for x in xs]
