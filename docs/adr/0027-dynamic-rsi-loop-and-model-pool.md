---
id: ADR-0027
title: Dynamic RSI metric-seeking orchestration loop and declarative multi-provider model pool
status: accepted
date: 2026-12-30
related: [ADR-0004, ADR-0005, ADR-0008, ADR-0010, ADR-0012, ADR-0013, ADR-0015, ADR-0017, ADR-0018, ADR-0023, INV-01, INV-04, INV-07, INV-08, INV-10, INV-13, INV-14, INV-15]
supersedes: null
---

# ADR-0027 — Dynamic RSI loop and declarative multi-provider model pool

## Context
- Users want to supply a verifiable goal and declare an explicit **pool of models across chosen providers** (e.g. `opencode-go/deepseek-v4.1-flash`, `opencode/deepseek-v4.1-flash-free`, Claude Code, Codex), letting Zabot iterate autonomously in a Recursive Self-Improvement (RSI) loop until the target metric is achieved.
- Before this decision:
  1. `OrchestratorConfig` required manual boilerplate `agents` (`command`, `args`) and `roles` maps instead of accepting a declarative `pool` / `--pool` list with automatic ACP CLI resolution via `zabot::accounts::launchFor()`.
  2. `OrchestratorEngine` did not measure a baseline on the starting commit, unconditionally overwrote `bestMetric` with regressed values, kept broken or regressed commits on `targetRef`, exited `completed` (0) when `metric` failed or `max_orchestrator_turns` expired without hitting `target`, and had no protected-path scrubbing, multi-sample aggregation, CSPRNG stdin seed, or `confirm_samples` check.
  3. Parallel write hypotheses editing the same file in a wave collided on sequential CAS merges, and when all pool models reached `max_concurrent` or temporary cooldown, tasks/turns failed immediately instead of waiting on event-driven timers (`INV-10`).

## Decision
1. **Declarative multi-provider model pool (`pool` in config, `--pool` on CLI):**
   - Accepts shorthand strings (`opencode-go/deepseek-v4.1-flash[@effort][#max_concurrent]`, `provider:model[@effort][#max_concurrent]`) and structured JSON objects.
   - Auto-resolves ACP CLI commands/args/readable paths via `zabot::accounts::launchFor()`, normalizing provider aliases (`opencode-go` -> `opencode`, `claude` -> `claude-code`) while preserving `profile.agent` for catalog billing and sandbox directories.
   - Automatically enables `Strategy::Auto`, `auto.spread_busy_load` (soft penalty per busy session so parallel tasks fan out across idle pool models), and strictly populates `auto.allow_models` from the declared pool only.
   - `AgentRouter::hasBusyEnabledProfile()` prevents tasks from failing when all profiles for a role are temporarily at `max_concurrent`.
2. **True RSI metric-seeking loop in `OrchestratorEngine` (`rsi` config block & `zabotctl rsi` CLI):**
   - **Baseline measurement:** Before Wave 1, measures the starting commit with multi-sample CSPRNG stdin seeds (`QRandomGenerator::system()->generate64()`); aborts with `setup_failed` (2) if `baseline_required` and unmeasurable, or exits `goal_met` (0) immediately if already achieved.
   - **Honest measurement (`INV-07`, `INV-08`):** Adds `rsi.protected_paths` to `SandboxPolicy::guarded` (read-only bind mount), blocks matching paths in `mayWrite`, scrubs/restores any protected modifications before commit/verify/metric, and optionally rejects binary files.
   - **Candidate evaluation (`selection_mode: "best_candidate"`, default):** Parallel write tasks are verified and measured independently in their isolated slots. A serialized proposal queue compares each candidate against `bestMetric` with `min_delta`, attempts pure-git 3-way merge when `bestRev` advanced concurrently (falling back to monotonic replacement when standalone candidate still wins), confirms target hits with `confirm_samples` fresh runs, and discards losers cleanly without merge-conflict crashes.
   - **Wave rollback (`selection_mode: "wave_integrate"`):** Measures `targetRef` at wave end and rolls back both `targetRef` and the integration checkout to `bestRev` when regressed or failed.
   - **Wave loop, stall pivots, session renewal, and cooldown waits:** Loops across waves with compact scoreboard prompts (`baseline`, `best`, `target`, gap, last 12 `rsiHistory` entries, current wave tasks), records every experiment in `<runDir>/results.tsv`, renews the orchestrator session every `session_max_turns` waves, emits `orchestration.rsi_stalled` and escalates strategy at `stall_threshold * 2^k`, waits on event-driven `QTimer` when all pool profiles cool down (`INV-10`), and returns `limit_reached` (4) instead of `completed` (0) when `max_waves` expires without hitting `target`.
3. **Zero-JSON CLI (`zabotctl rsi start|resume|stop|status|list|clean`):**
   - Synthesizes and persists `<runDir>/config.json` from CLI flags (`--project`, `--goal`, `--pool`, `--metric-cmd`, `--metric-pattern`, `--direction`, `--target`, `--verify-cmd`, `--protected`, `--max-waves`, `--max-concurrent`, `--selection`, `--auto-profile`) so runs are resumable without writing a manual config file.
4. **Backward compatibility:**
   - All RSI behavior is gated behind `rsi.enabled && !m_opts.conversation`, leaving Dev Mode sessions (ADR-0022 to ADR-0026) and existing `orchestrator.json` flows unchanged.

## Consequences
- **Benefits:** One command launches a multi-provider model pool into a resilient, honest, monotonic RSI optimization loop with zero merge conflicts between competing parallel hypotheses.
- **Costs:** Slightly higher disk/git work per parallel candidate when `best_candidate` evaluates isolated slots and replays 3-way merges; mitigated by ADR-0023 reusable slots and `confirm_samples` only running on target hits.
- **Affected invariants:** Strengthens `INV-07`, `INV-08`, and `INV-10`; preserves `INV-01`, `INV-02`, `INV-04`, `INV-13`, `INV-14`, and `INV-15`.

## Alternatives considered
| Alternative | Why not |
|---|---|
| Keep static `goal.json` lanes only | Cannot dynamically decompose sub-problems, change strategy, or maintain a shared board/artifact graph |
| Merge all parallel tasks into `targetRef` before measuring | Competing hypotheses editing the same file collide constantly on merge |
| Fail immediately when a model hits `max_concurrent` or cooldown | Breaks multi-hour / multi-day autonomous RSI loops |

## Verification
- Unit tests in `tests/orchestrator/tst_orchestrator.cpp` (pool parsing, alias launch resolution, RSI config validation, router busy-load spreading, store/TSV round-trip).
- E2E suite in `tests/orchestrator/test_rsi_e2e.py` (multi-wave `goal_met`, regression rejection/rollback in both modes, protected path tamper prevention, parallel competing candidates on the same file across a 2-model pool, `max_waves` exit code 4, zero-JSON `zabotctl rsi start`).
- Live validation with real OpenCode DeepSeek Flash 4.1 runs recorded under `docs/benchmarks/`.
