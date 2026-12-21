---
id: auto-router-live-eval-2026-12-21
title: Auto router & effort-aware live evaluation (2026-12-21)
status: current
updated: 2026-12-21
related: [ADR-0017, ADR-0018, INV-01, INV-15]
---

# Auto router & effort-aware live evaluation (2026-12-21)

## Environment and orchestrator

- **Orchestrator reference:** Gemini Helium (`xhigh` effort; Artificial Analysis Intelligence Index v5.1: 55 at `xhigh`, 50 at `high`).
- **Sandbox:** `bwrap` enabled (`hide_home: true`, isolated temp directories per **INV-15**).
- **CLI:** `opencode acp` (v2.5.1), `codex` (v0.178.0, ChatGPT auth), `claude` (v2.1.352, not logged in).
- **Bug caught & fixed during live run:** `Sandbox::agentWritable/agentReadable/agentMasked` in `src/core/goals/Sandbox.cpp` matched `"opencode"` only, omitting `~/.local/share/opencode` when `"agent": "opencode-go"` was used inside `bwrap`.

## Availability & auth findings

| Requested model | Local ACP availability | Notes |
|---|---|---|
| `opencode-go/deepseek-v4.1-flash` | Available | Accepts `effort` (`low`, `high`) |
| `opencode-go/muse-ember-1.1` | Available | Accepts `effort` (`low`, `high`) |
| `opencode-go/claude-haiku-5-5` | Available | Accepts `effort` (`low`, `high`); initial probe hit `init timeout`, re-probes passed in 6.26 s–7.86 s |
| `opencode-go/iceman-contributor-free` | Available | Timed out at 45 s on first task |
| `opencode-go/subq-savant-1.4-free` | Available | Rejects `effort=medium` (`-32602`) |
| `opencode-go/muse-spark-1.3-contributor` | **Not listed** | Cataloged in `model-catalog.json`, absent from local `opencode models` output |
| `opencode/*` free models (9 total) | Available | 8/9 passed; `nemotron-3.5-lightning-free` timed out at 45 s |
| `claude-agent/haiku`, `claude-agent/sonnet` | Listed in `opencode acp` | **Auth blocked**: `Claude Code is not logged in. Run claude auth login` |
| `codex` | Logged in (ChatGPT) | Serves OpenAI models, not Claude Haiku/Sonnet 5.5 |

## Live standardized coding benchmark (`range_merge.py` + `unittest`, 45 s timeout)

| Provider | Model | Effort | Outcome | TTFT (ms) | Duration (ms) | Tool calls | Notes |
|---|---|---|---:|---:|---:|---:|---|
| `opencode-go` | `opencode-go/muse-ember-1.1` | `high` | PASS | 1086 | 5415 | 5 | Accepted `effort` |
| `opencode` | `opencode/muse-ember-1.1-free` | `medium` | PASS | 1063 | 5757 | 5 | Accepted `effort` |
| `opencode-go` | `opencode-go/muse-ember-1.1` | `low` | PASS | 937 | 6251 | 6 | Accepted `effort` |
| `opencode-go` | `opencode-go/claude-haiku-5-5` | `low` | PASS | 2608 | 6264 | 6 | Re-probe; accepted `effort` |
| `opencode-go` | `opencode-go/claude-haiku-5-5` | `high` | PASS | 2935 | 7858 | 7 | Re-probe; accepted `effort` |
| `opencode` | `opencode/deepseek-v4.1-flash-free` | `medium` | PASS | 1563 | 9385 | 5 | Rejected `effort=medium` (`-32602`) |
| `opencode-go` | `opencode-go/subq-savant-1.4-free` | `medium` | PASS | 10637 | 11365 | 6 | Rejected `effort=medium` (`-32602`) |
| `opencode` | `opencode/flint-v1.1-free` | `medium` | PASS | 741 | 15244 | 5 | Rejected `effort=medium` (`-32602`) |
| `opencode-go` | `opencode-go/deepseek-v4.1-flash` | `high` | PASS | 12726 | 17150 | 5 | Accepted `effort` |
| `opencode-go` | `opencode-go/deepseek-v4.1-flash` | `low` | PASS | 12732 | 17636 | 5 | Accepted `effort` |
| `opencode` | `opencode/big-pickle` | `medium` | PASS | 2746 | 20079 | 7 | Rejected `effort=medium` (`-32602`) |
| `opencode` | `opencode/hy4-flash-free` | `medium` | PASS | 2985 | 22396 | 6 | Rejected `effort=medium` (`-32602`) |
| `opencode` | `opencode/iceman-free` | `medium` | PASS | 2222 | 23461 | 7 | Rejected `effort=medium` (`-32602`) |
| `opencode` | `opencode/mimo-v2.6-flash-free` | `medium` | PASS | 1906 | 27171 | 6 | Rejected `effort=medium` (`-32602`) |
| `opencode` | `opencode/nemotron-3.5-super-vl-free` | `medium` | PASS | 1603 | 28932 | 6 | Accepted `effort` |
| `opencode-go` | `opencode-go/iceman-contributor-free` | `medium` | FAIL | 2907 | 44294 | 7 | Timeout (45 s) |
| `opencode` | `opencode/nemotron-3.5-lightning-free` | `medium` | FAIL | 1012 | 42902 | 13 | Timeout (45 s) |
| `claude-agent` | `claude-agent/haiku` | `medium` | FAIL | - | 936 | 0 | Not logged in |
| `claude-agent` | `claude-agent/sonnet` | `medium` | FAIL | - | 736 | 0 | Not logged in |

## Key lessons for the next iteration

1. **Cross-benchmark scale harmonization:** Mixing raw Artificial Analysis Intelligence Index v5.1 scores (`0.13–0.58`) with vendor-reported `SWE-bench Verified` (`0.742`) or `LongBench V2` (`0.68`) lets `flint-v1.1-free` and `subq-savant-1.4-free` outrank `claude-sonnet-5.5` (`0.54`) on raw `0–1` numbers. A follow-up ADR should normalize each benchmark onto a common frontier percentile or z-score scale before weighting.
2. **Per-model effort capability probing:** Seven free OpenCode models reject `session/set_config_option(effort=medium)` with `-32602`, so `ModelCatalog::supportedEfforts` should be populated from `configOptions` during live probes.
3. **Bayesian calibration worked immediately:** After inserting the empirical outcomes into `te_model_outcomes`, `balanced` and `fastest` flipped to `opencode-go/deepseek-v4.1-flash@minimal` (`Q_eff=0.46`, `prior=0.35`, `local=0.75`, `n=4`) and `value`/`free_first` adjusted `flint-v1.1-free` from `0.64 -> 0.65`.

## End-to-end live `Auto` orchestrator run (`live-auto-2`)

After fixing `Sandbox.cpp` to mount OpenCode auth directories for `"agent": "opencode-go"`, a live `zabotctl run start` (`profile: "value"`, `consider_effort: true`, `allowed_efforts: ["low", "medium", "high"]`, `bwrap` enabled) completed in ~20 s with exit code `0`:

- Orchestrator selected by `Auto`: `go-haiku` (`opencode-go/claude-haiku-5-5`, `cost_multiplier: 0.37`).
- Implement worker selected by `Auto`: `free-muse` (`opencode/muse-ember-1.1-free`, `billing_mode: "free"`, `cost_multiplier: 0.37`).
- Outcome: `t1-c98e4e` fixed `clamp()` in an isolated worktree, passed `python3 -m unittest test_math_utils.py`, and CAS-merged (`d4d93c22d0`).
