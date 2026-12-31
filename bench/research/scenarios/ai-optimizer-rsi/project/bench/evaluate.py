import math
import random
import sys

sys.path.insert(0, ".")
import optimizer


def rosenbrock(x):
    loss = 0.0
    g = [0.0] * len(x)
    for i in range(len(x) - 1):
        a = 1.0 - x[i]
        b = x[i + 1] - x[i] * x[i]
        loss += a * a + 100.0 * b * b
        g[i] += -2.0 * a - 400.0 * x[i] * b
        g[i + 1] += 200.0 * b
    return loss, g


def ill_quad(x, scales):
    loss = sum(0.5 * s * v * v for s, v in zip(scales, x))
    g = [s * v for s, v in zip(scales, x)]
    return loss, g


def run_task(init_p, fn, steps=350, noise_std=0.0, seed=0):
    rng = random.Random(seed)
    p = list(init_p)
    state = {}
    last = float("inf")
    for t in range(1, steps + 1):
        loss, g = fn(p)
        if not math.isfinite(loss) or any(not math.isfinite(v) for v in g):
            return 1e6
        if noise_std > 0.0:
            g = [v + rng.gauss(0.0, noise_std) for v in g]
        p, state = optimizer.step(p, g, state, t)
        if any(not math.isfinite(v) for v in p):
            return 1e6
        last = loss
    final_loss, _ = fn(p)
    return min(final_loss, last) if math.isfinite(final_loss) else 1e6


def main():
    scales = [1.0, 5.0, 25.0, 125.0, 500.0]
    losses = [
        run_task([-1.2, 1.0], rosenbrock, steps=400),
        run_task([-1.0, 1.0, -0.8, 0.9], rosenbrock, steps=500),
        run_task([2.0, -2.0, 1.5, -1.5, 1.0], lambda x: ill_quad(x, scales), steps=300),
        run_task([2.5, -2.0, 1.8, -1.2, 0.9], lambda x: ill_quad(x, scales), steps=300, noise_std=0.05, seed=42),
    ]
    mean_loss = sum(losses) / len(losses)
    print(f"loss={mean_loss:.6f}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
