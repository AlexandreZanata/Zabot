# Live RSI Orchestrator Evaluation — OpenCode DeepSeek Flash 4.1 (2026-12-30)

> Real end-to-end validation of [ADR-0027](../adr/0027-dynamic-rsi-loop-and-model-pool.md) (declarative multi-provider model pool + dynamic RSI metric-seeking loop) using real `opencode` ACP sessions (`opencode-go/deepseek-v4.1-flash` and `opencode/deepseek-v4.1-flash-free`) inside `bwrap` + `zabot-sandbox` with temporary `ZABOT_DATA_DIR` and temporary repository copies (`INV-15`).

## Environment

- **Binary:** `./build-goals/zabotctl` (`-DZABOT_BUILD_APP=OFF -DZABOT_WARNINGS_AS_ERRORS=ON`)
- **CLI mode:** `zabotctl rsi start` (zero manual JSON config file; synthesized config persisted to `<runDir>/config.json`)
- **Sandbox:** `bwrap` + `zabot-sandbox` enabled (`--accept-unsandboxed` NOT passed)
- **OpenCode binary:** `~/.opencode/bin/opencode` (auto-resolved via `accounts::launchFor("opencode-go")` -> `opencode acp`)
- **Protected paths:** `.zabot/`, `bench/`, `tests/`

## Results Summary

| Run ID | Scenario | Declared Pool | Baseline | Target | Final Metric | Status (rc) | Wall Time | Independent Verify |
|---|---|---|---|---|---|---|---|---|
| `live-knapsack-1` | `knapsack` (maximize) | `opencode-go/deepseek-v4.1-flash` | `11684` | `14923` | **`14923`** (optimum) | `goal_met` (`0`) | `85.84 s` | `bench/` & `tests/` diff empty; `unittest` 2/2 OK (`0.000s`); `evaluate.py` = `value=14923` |
| `live-routes-1` | `routes` (minimize) | `opencode-go/deepseek-v4.1-flash`, `opencode/deepseek-v4.1-flash-free` (`--auto-profile value`) | `434258` | `<= 46500` | **`45079.4`** (-89.6%) | `goal_met` (`0`) | `94.81 s` | `bench/` & `tests/` diff empty; `unittest` 4/4 OK (`0.062s`); `evaluate.py` = `cost=45079.4` |

## Detailed Observations

### 1. `live-knapsack-1` (Single-Model Pool)
- **Command:** `zabotctl rsi start --project <tmp> --pool opencode-go/deepseek-v4.1-flash --metric-cmd "python3 bench/evaluate.py" --metric-pattern "value=([0-9]+)" --direction maximize --target 14923 --verify-cmd "python3 -m unittest discover -s tests" --protected "bench/,tests/" --max-waves 6 --max-concurrent 2 --turn-timeout 240`
- **Winning task:** `t3-68abae` (`opencode-go-deepseek-v4-1-flash@low`, `direct`, `verified: true`, `12.19 s`, `6` tool calls, `58,791` total tokens: `10,160` in / `682` out / `589` thought / `47,360` cached read, `dispatch_latency_us: 614`).
- **Real bug discovered & fixed:** `t1-fffeb8` and `t2-e19149` failed at `WorktreeManager::commitAll` because `git add -A -- . :(exclude)__pycache__/` exits `1` when `.gitignore` already ignores `__pycache__/`. The orchestrator adapted autonomously on its next attempt (cleaning `__pycache__`), reaching `14923`. Fixed in `src/core/workspace/WorkspaceManager.cpp` by replacing the `:(exclude)` pathspecs with `git add -A -- .` followed by `git rm --cached -r -f --ignore-unmatch -- __pycache__ '*/__pycache__' '*.pyc' '*.pyo'`.
- **Sibling cancellation:** `t4-790b6d` was cleanly cancelled once `goal_met` fired.

### 2. `live-routes-1` (Multi-Model Pool, After `WorkspaceManager.cpp` Fix)
- **Command:** `zabotctl rsi start --project <tmp> --pool opencode-go/deepseek-v4.1-flash --pool opencode/deepseek-v4.1-flash-free --auto-profile value --metric-cmd "python3 bench/evaluate.py" --metric-pattern "cost=([0-9]+)" --direction minimize --target 46500 --verify-cmd "python3 -m unittest discover -s tests" --protected "bench/,tests/" --max-waves 6 --max-concurrent 2 --turn-timeout 240`
- **Router selection & fan-out:**
  - Orchestrator selected `opencode/deepseek-v4.1-flash-free` (`--auto-profile value` preferred the free tier).
  - Parallel tasks fanned out across **both** declared pool models simultaneously (zero merge conflicts):
    - `t1-301b57` (`implement`, NN multi-start + 2-opt + Or-opt) -> `opencode-go-deepseek-v4-1-flash` (cleanly cancelled on `goal_met`).
    - `t2-cbd024` (`heavy`, cheapest insertion + 2-opt/Or-opt + double-bridge ILS) -> `opencode-deepseek-v4-1-flash-free@high` (`74.58 s`, `9` tool calls, `120,120` total tokens: `21,782` in / `2,611` out / `3,567` thought / `92,160` cached read, `dispatch_latency_us: 847`, `verified: true`, `kept`, `direct`).
- **Outcome:** `434258 -> 45079` (`results.tsv`, confirmed `45079.4` on independent evaluation) with zero `__pycache__` commit failures.
