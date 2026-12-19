"""Prime counting."""


def count_primes(n):
    """Number of primes p with 2 <= p < n."""
    total = 0
    for k in range(2, n):
        prime = True
        for d in range(2, k):
            if d * d > k:
                break
            if k % d == 0:
                prime = False
                break
        if prime:
            total += 1
    return total
