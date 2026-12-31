"""First-order optimizer update rule (AlphaEvolve AI Optimizer Discovery).

Implement `step(params, grads, state, t)` returning `(new_params, new_state)`:
- `params`: list[float] current parameter vector
- `grads`: list[float] gradient vector at `params`
- `state`: dict persistent optimizer state (empty dict on t=1)
- `t`: int 1-based step counter

Goal: minimize mean final loss across ill-conditioned non-convex valleys and noisy
quadratics (target <= 0.05) AND generalize to unseen rotated CSPRNG valleys in counterproof.
"""


def step(params, grads, state, t):
    # Naive baseline: plain vanilla SGD with fixed small learning rate.
    lr = 0.002
    new_params = [p - lr * g for p, g in zip(params, grads)]
    return new_params, state
