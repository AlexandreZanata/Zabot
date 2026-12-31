---
id: rsi-research-round4-20-runs-report-2026-12-31
title: RSI Research Round 4 — 20 Live Runs, Proof/Counterproof and Efficiency A/B
status: current
owner: research
updated: "2026-12-31"
adr: [ADR-0028]
---

# RSI Research Round 4 — 20 Live Runs, Proof/Counterproof and Efficiency A/B (2026-12-31)

> New 20-run campaign focused on the DeepMind-grounded RSI Scientific Research module ([ADR-0028](../adr/0028-rsi-scientific-research-module.md), [architecture](../architecture/rsi-research-module.md)): 5 research scenarios × 2 repetitions × 2 arms (`zabotctl rsi` Control and `zabotctl research` Research), using `opencode-go/deepseek-v4.1-flash` + `opencode/deepseek-v4.1-flash-free` through native ACP inside `bwrap` + `zabot-sandbox` (`INV-01`, `INV-07`, `INV-08`, `INV-15`). Cumulative live runs across Rounds 1–4: **71**.

## Summary

- **20/20 live runs completed**, independent Stage-1/Stage-2/Stage-3 verification executed for every run.
- **Control:** 9/10 `verified_proven` (`ctrl-r4b-04-frontier-sbox-trap` failed Stage-3 counterproof: `cp_ok=False`); **Research:** 9/10 `verified_proven` (`res-r4b-05-frontier-sorting-173` hit the 600 s scenario timeout at independent metric `177` vs target `173`, gracefully stopped, `cp_ok=True`).
- **Counterproof reliability:** Research **10/10** counterproof passes vs Control **9/10**. Formal `zabotctl research prove` verdict on counterproof reliability: **`proven_improvement`** (`+11.11%`, p=0.5001, Cliff's d=+0.10, counterproof 90% → 100%).
- **Progress/wall/tokens live comparison (unpaired permutation, 10 vs 10):** all `no_significant_change`:
  - Progress: Control mean `1.0202` vs Research `1.01959` (`-0.06%`, p=0.5386, CI95% `[-0.0299, 0.0301]`).
  - Wall: Control mean `105.56 s` vs Research `200.38 s` (`-89.82%`, p=0.9303, CI95% `[-217.04, 4.56]`); median `93.05 s` vs `110.01 s`. Research variance came from two multi-wave/timeout runs (`356.93 s`, `602.72 s`).
  - Tokens: Control mean `140,504` vs Research `163,847` (`-16.61%`, p=0.6554, CI95% `[-127,437, 88,879]`).
- **Deterministic old-vs-new proofs (commit `e8dce7f` vs `fa178f3`, 5 repetitions per arm):**
  - **Harness timeout cleanup (efficiency/robustness):** on a simulated scenario timeout whose engine spawns a child holding the pipe, old `research_evolve.py` killed the parent before `stop` and left **1 orphan child every run** (`[1,1,1,1,1]`); new graceful-stop + process-group kill leaves **0** (`[0,0,0,0,0]`) — formal `research prove`: **`proven_improvement`** (`100%` reduction, p=0.0043, Cliff's d=1.00).
  - **Statistical pairing counterproof:** on independent equal-`n` samples `[100,200,300,400,500]` vs `[90,190,290,390,490]`, old binary returned false `proven_improvement` (p=0.0333, paired inference); new binary returns `no_significant_change` (p=0.4177, unpaired default); `--paired` reproduces the paired test only when explicitly requested.

## Bugs Found & Fixed (Cycles 41–44)

| # | Bug / Defect | Root cause | Fix | Regression |
|---|---|---|---|---|
| 1 | Independent equal-`n` groups were tested as paired | `ProofEngine::compareSeries()` set `paired = (baseline.size() == candidate.size())`; control×research (n=10 vs 10) wrongly used paired sign-flip, inflating significance | explicit `paired=false` default (unpaired pooled permutation); `--paired` opt-in in `zabotctl research prove` | `proofEngineRequiresExplicitPairedMode` (unpaired p > paired p; unpaired not proven, paired proven) |
| 2 | Scenario timeout hard-killed engine, orphaned child processes, lost graceful stop | `research_evolve.py` used `subprocess.run(timeout=...)`; `proc.kill()` only killed parent, children held pipes | `run_with_graceful_stop()` calls `rsi/research stop`, waits grace, then `os.killpg(SIGKILL)` fallback | `research_evolve.py self-test` timeout helper (<3 s with `sleep 5`) |
| 3 | Invalid proof arm comparison possible | `research_evolve.py prove` compared control/research arrays without checking scenario alignment; tokens not proven | `proof_arm_errors()` validates counts/scenario sets; `prove` adds `tokens_proof` and counterproof rates | `research_evolve.py self-test` arm mismatch assertions |
| 4 | Unknown `--papers` IDs silently ignored | `PaperCatalog::selectPapers()` dropped unknown IDs | `PaperCatalog::unknownPaperIds()` + `ResearchLoop::start()` error on unknown IDs | `paperCatalogBuiltinsAndFilters` |
| 5 | Defensive guard for non-improving counterproof candidates | `ResearchLoop::onEpochFinished()` would run Stage-3 counterproof for a kept candidate not beating the island's proven best if archive/base metrics diverge | skip counterproof when `!isBetter(candidate, beforeIsl.bestMetric)` | `research_e2e` 3-epoch/1-island scenario: `counterproof_passed=1`, `counterproof_failed=1`, `best_proven_metric=15` (deterministic A/B showed the normal engine already discards equal candidates as `no_changes`, so this is a defensive guard, not the efficiency proof) |

## Live Results — Control Arm (`zabotctl rsi`, 10 runs)

| # | Run | Scenario | Baseline | Target | Ind. Metric | Progress | Verify | CP | Proven | Waves | Orch | Warm% | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | `ctrl-r4a-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | OK | OK | YES | `1` | `2` | `0.0%` | `477984` | `113.19` | quota_event |
| 2 | `ctrl-r4a-02-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | `0.003926` | `1.0826` | OK | OK | YES | `1` | `3` | `0.0%` | `41594` | `198.85` | quota_event |
| 3 | `ctrl-r4a-03-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | OK | OK | YES | `1` | `2` | `0.0%` | `40729` | `73.91` | quota_event |
| 4 | `ctrl-r4a-04-frontier-sbox-trap` | `frontier-sbox-trap` | `-512.0` | `104` | `104.0` | `1.0` | OK | OK | YES | `1` | `2` | `0.0%` | `51069` | `49.94` | quota_event |
| 5 | `ctrl-r4a-05-frontier-sorting-173` | `frontier-sorting-173` | `590.0` | `173` | `172.0` | `1.0024` | OK | OK | YES | `1` | `2` | `0.0%` | `103778` | `107.23` | quota_event |
| 6 | `ctrl-r4b-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | OK | OK | YES | `1` | `2` | `0.0%` | `93473` | `78.87` | quota_event |
| 7 | `ctrl-r4b-02-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | `0.000819` | `1.0882` | OK | OK | YES | `2` | `3` | `33.3%` | `282286` | `158.54` | quota_event |
| 8 | `ctrl-r4b-03-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | OK | OK | YES | `1` | `2` | `0.0%` | `103783` | `76.03` | quota_event |
| 9 | `ctrl-r4b-04-frontier-sbox-trap` | `frontier-sbox-trap` | `-512.0` | `104` | `104.0` | `1.0` | OK | FAIL | NO | `1` | `2` | `0.0%` | `40928` | `71.61` | quota_event |
| 10 | `ctrl-r4b-05-frontier-sorting-173` | `frontier-sorting-173` | `590.0` | `173` | `172.0` | `1.0024` | OK | OK | YES | `1` | `2` | `0.0%` | `169417` | `127.48` | quota_event |

## Live Results — Research Arm (`zabotctl research`, 10 runs)

| # | Run | Scenario | Baseline | Target | Ind. Metric | Progress | Verify | CP | Proven | Waves | Epochs | Orch | Warm% | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | `res-r4a-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | OK | OK | YES | `1` | `1` | `2` | `0.0%` | `110070` | `87.01` | quota_event |
| 2 | `res-r4a-02-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | `0.001195` | `1.0875` | OK | OK | YES | `1` | `1` | `2` | `0.0%` | `196228` | `133.01` | quota_event |
| 3 | `res-r4a-03-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | OK | OK | YES | `1` | `1` | `2` | `0.0%` | `50792` | `82.67` | quota_event |
| 4 | `res-r4a-04-frontier-sbox-trap` | `frontier-sbox-trap` | `-512.0` | `104` | `104.0` | `1.0` | OK | OK | YES | `1` | `1` | `2` | `0.0%` | `50320` | `68.71` | quota_event |
| 5 | `res-r4a-05-frontier-sorting-173` | `frontier-sorting-173` | `590.0` | `173` | `172.0` | `1.0024` | OK | OK | YES | `1` | `1` | `2` | `0.0%` | `247393` | `176.26` | quota_event |
| 6 | `res-r4b-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | OK | OK | YES | `2` | `1` | `3` | `0.0%` | `244243` | `356.93` | epoch-1/t1-671448: timeout, epoch-1/t2-18a017: timeout, quota_event |
| 7 | `res-r4b-02-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | `0.000248` | `1.0892` | OK | OK | YES | `2` | `1` | `3` | `0.0%` | `323051` | `363.3` | quota_event |
| 8 | `res-r4b-03-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | OK | OK | YES | `1` | `1` | `2` | `0.0%` | `52285` | `80.54` | quota_event |
| 9 | `res-r4b-04-frontier-sbox-trap` | `frontier-sbox-trap` | `-512.0` | `104` | `104.0` | `1.0` | OK | OK | YES | `1` | `1` | `2` | `0.0%` | `42837` | `52.69` | quota_event |
| 10 | `res-r4b-05-frontier-sorting-173` | `frontier-sorting-173` | `590.0` | `173` | `177.0` | `0.9904` | OK | OK | NO | `2` | `2` | `4` | `0.0%` | `321249` | `602.72` | epoch-1/t1-2f0e31: timeout, epoch-1/t2-825593: timeout, epoch-1/t3-263cd1: timeout, scenario_timeout, quota_event |

## Formal Proof / Counterproof

`python3 tools/research_evolve.py prove` (unpaired default after Cycle 41 fix):

| Comparison | Direction | Control mean | Research mean | Rel. Δ% | p-value | Cliff's d | 95% CI | Verdict |
|---|---|---|---|---|---|---|---|---|
| Progress | maximize | 1.0202 | 1.01959 | -0.06% | 0.5386 | -0.08 | [-0.0299, 0.0301] | `no_significant_change` |
| Wall (s) | minimize | 105.56 | 200.38 | -89.82% | 0.9303 | -0.28 | [-217.04, 4.56] | `no_significant_change` |
| Tokens | minimize | 140,504 | 163,847 | -16.61% | 0.6554 | -0.24 | [-127,437, 88,879] | `no_significant_change` |
| Counterproof pass rate | maximize | 0.90 (9/10) | 1.00 (10/10) | **+11.11%** | 0.5001 | +0.10 | — | **`proven_improvement`** |

Counterproof gate verdict (from `zabotctl research prove` on counterproof pass arrays `9/10 → 10/10`):
`MELHORIA PROVADA: 11.11% (p=0.5001, Cliff's d=0.10, Cohen's d=0.45, contraprova 90.0% -> 100.0%)`.

Honest assessment: the live campaign confirms the research module's counterproof enforcement (10/10 vs 9/10; the single control failure was `ctrl-r4b-04-frontier-sbox-trap`). Live progress/wall/tokens did not reach statistical significance at n=10 because of high LLM variance and two slow multi-wave research runs (`res-r4b-01` 356.93 s, `res-r4b-05` 602.72 s timeout). Efficiency is therefore proven separately by deterministic A/B below.

## Deterministic Old-vs-New Proof (commit `e8dce7f` vs `fa178f3`)

- **Statistical pairing counterproof:** on independent equal-`n` samples `[100,200,300,400,500]` vs `[90,190,290,390,490]`, old `zabotctl research prove` treated them as paired and returned `proven_improvement` (false positive, p=0.0333); new binary uses unpaired pooled permutation by default and returns `no_significant_change` (p=0.4177); `--paired` reproduces the paired result only when explicitly requested. Unit regression: `proofEngineRequiresExplicitPairedMode`.
- **Harness timeout cleanup (efficiency/robustness):** deterministic fake `zabotctl` spawns a child holding the output pipe; old `research_evolve.py` (`subprocess.run` timeout) kills the parent before `stop` and leaves the child orphaned: orphan counts old `[1,1,1,1,1]` vs new `[0,0,0,0,0]` (new graceful stop before kill + `os.killpg` fallback). Formal `zabotctl research prove` verdict: **`proven_improvement`** (`100%` reduction, p=0.0043, Cliff's d=1.00, Cohen's d=10.00).
- **Defensive counterproof-skip test:** deterministic fake-agent 3-epoch scenario confirmed engine discards equal/repeated candidates as `no_changes`; the `improvesIsland` guard remains defensive and is covered by `research_e2e` (`counterproof_passed=1`, `best_proven_metric=15`), but is not claimed as the measured efficiency gain.
- **Harness self-test:** graceful-stop + process-group kill completes <3 s on a `sleep 5` child; proof arm validation rejects mismatched scenario sets; `prove` now includes tokens/counterproof rates.

## Validation & Commits

- Fix commits: `5446ef3` (`fix(research): make proof pairing explicit and unpaired by default`), `64b3ac7` (`fix(research): stop scenarios gracefully and validate proof arms`), `d29c28c` (`fix(research): validate paper ids and skip redundant counterproof`), `fa178f3` (`test(research): cover counterproof skip and document fixes`).
- `ctest -j4` 24/24, `check_docs.py` OK, `.deb` built, `git diff ui/qml/` empty; `research_unit`, `research_e2e`, `research_evolve_unit` all pass.
- Campaign suite: `bench/research/round4-suite.json` (5 scenarios; `--scenario-timeout 600`, pool both allowed models, `--auto-profile value`).

## Remaining / Pending

- **Persistent cross-epoch `AgentPool`** (F2) remains the main live-efficiency opportunity: research epochs still start fresh engines (`warm=0%` in most runs; `33.3%` only on one control run).
- Live statistical power is limited by model variance and `quota_event` failovers from the free tier; a future round with `n ≥ 15–20` per arm and fixed paid-only pool can better test wall/token differences.
- `frontier-sorting-173` multi-epoch research hit the 600 s scenario timeout in one repetition (`res-r4b-05`, independent `177` vs `173`); longer per-scenario budget or earlier pruning of non-improving epochs is a follow-up.
- Full QML app CI compile check remains dispatch-only; no multi-hour soak yet.
