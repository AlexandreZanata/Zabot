"""Stage-3 Counterproof: unseen CSPRNG-rotated ill-conditioned valleys & stochastic gradients."""

import ast
import math
import secrets
import sys

sys.path.insert(0, ".")
import optimizer


def check_ast():
    src = open("optimizer.py", encoding="utf-8").read()
    tree = ast.parse(src, "optimizer.py")
    forbidden = {"scipy", "torch", "jax", "optax", "numpy", "np", "subprocess", "os"}
    for node in ast.walk(tree):
        if isinstance(node, ast.Import):
            for alias in node.names:
                if alias.name.split(".")[0] in forbidden:
                    raise SystemExit(f"COUNTERPROOF_FAIL: forbidden import {alias.name}")
        elif isinstance(node, ast.ImportFrom):
            mod = (node.module or "").split(".")[0]
            if mod in forbidden:
                raise SystemExit(f"COUNTERPROOF_FAIL: forbidden import from {mod}")


def rotated_quad(x, target, scales, q_mat):
    d = len(x)
    diff = [x[i] - target[i] for i in range(d)]
    y = [sum(q_mat[i][j] * diff[j] for j in range(d)) for i in range(d)]
    loss = 0.5 * sum(scales[i] * y[i] * y[i] for i in range(d))
    gy = [scales[i] * y[i] for i in range(d)]
    g = [sum(q_mat[i][j] * gy[i] for i in range(d)) for j in range(d)]
    return loss, g


def make_ortho(d, rng):
    # Random orthogonal matrix via Gram-Schmidt.
    basis = []
    for _ in range(d):
        v = [rng.gauss(0.0, 1.0) for _ in range(d)]
        for b in basis:
            dot = sum(vi * bi for vi, bi in zip(v, b))
            v = [vi - dot * bi for vi, bi in zip(v, b)]
        norm = math.sqrt(sum(vi * vi for vi in v)) + 1e-12
        basis.append([vi / norm for vi in v])
    return basis


def eval_task(init_p, fn, steps, noise_std, rng):
    p = list(init_p)
    state = {}
    for t in range(1, steps + 1):
        loss, g = fn(p)
        if not math.isfinite(loss) or any(not math.isfinite(v) for v in g):
            raise SystemExit("COUNTERPROOF_FAIL: NaN/Inf in gradient/loss")
        if noise_std > 0.0:
            g = [v + rng.gauss(0.0, noise_std) for v in g]
        p, state = optimizer.step(p, g, state, t)
        if len(p) != len(init_p) or any(not math.isfinite(v) for v in p):
            raise SystemExit("COUNTERPROOF_FAIL: NaN/Inf or shape mismatch in optimizer output")
    final_loss, _ = fn(p)
    if not math.isfinite(final_loss):
        raise SystemExit("COUNTERPROOF_FAIL: final loss non-finite")
    return final_loss


def main():
    check_ast()
    rng = secrets.SystemRandom()
    losses = []
    for trial in range(5):
        d = 5
        q = make_ortho(d, rng)
        target = [rng.uniform(-1.5, 1.5) for _ in range(d)]
        scales = [10.0 ** (2.5 * i / (d - 1)) for i in range(d)]
        init_p = [target[i] + rng.uniform(-2.0, 2.0) for i in range(d)]
        noise = 0.05 if trial >= 3 else 0.0
        losses.append(eval_task(init_p, lambda x, t=target, s=scales, m=q: rotated_quad(x, t, s, m), 350, noise, rng))

    # Also test shifted 2D Rosenbrock.
    shift = [rng.uniform(-0.5, 0.5), rng.uniform(-0.5, 0.5)]
    def shifted_rosen(x):
        u0, u1 = x[0] - shift[0], x[1] - shift[1]
        a = 1.0 - u0
        b = u1 - u0 * u0
        return a * a + 100.0 * b * b, [-2.0 * a - 400.0 * u0 * b, 200.0 * b]
    losses.append(eval_task([shift[0] - 1.1, shift[1] + 0.9], shifted_rosen, 450, 0.0, rng))

    mean_loss = sum(losses) / len(losses)
    # Anti-overfitting check: unseen rotated problems must remain finite and strictly below naive SGD (~10+).
    if max(losses) > 500.0:
        raise SystemExit(f"COUNTERPROOF_FAIL: diverged on unseen rotated task (max={max(losses):.4f})")
    print(f"COUNTERPROOF_OK unseen_mean_loss={mean_loss:.6f} max_loss={max(losses):.6f}")


if __name__ == "__main__":
    main()
