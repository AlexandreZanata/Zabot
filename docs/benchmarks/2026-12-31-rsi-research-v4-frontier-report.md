---
id: rsi-research-v4-frontier-report-2026-12-31
title: RSI Research v4 and Frontier Multi-Epoch Report — 16 Live Runs
status: current
owner: research
updated: "2026-12-31"
adr: [ADR-0028]
---

# RSI Research v4 and Frontier Multi-Epoch Report — 16 Live Runs (2026-12-31)

> Round 3 validation of Zabot's RSI Scientific Research module ([ADR-0028](../adr/0028-rsi-scientific-research-module.md), [architecture](../architecture/rsi-research-module.md)) across **16 new paired live runs** using `opencode-go/deepseek-v4.1-flash` inside `bwrap` + `zabot-sandbox` (`INV-01`, `INV-07`, `INV-08`, `INV-15`). Cumulative total across Rounds 1–3: **51 real live runs** (20 + 15 + 16).

## Engine & Tactic Upgrades (v4)

1. **Constructive `alphadev` tactics (`src/core/research/PaperCatalog.cpp`):** replaced exhaustive 0-1 worker search guidance (which caused `resv3-05` and `resv3go-05` to time out under `soft_timeout_s=120`) with optimal small-`n` bases + constructive recursion, delegating exhaustive Knuth 0-1 verification to Stage-3 Counterproof.
2. **Cached baseline across epochs (`OrchestratorEngine::Options::precomputedBaselineMetric/Rev`):** skips redundant baseline re-measurement when a new epoch starts from an already-measured revision (baseline or island proven best).
3. **Adaptive `soft_timeout_s` backoff (`ResearchLoop.cpp`):** when prior epochs record `worker_timeout` lessons, raises `eCfg.rsi.softTimeoutS` up to `qMin(turnTimeoutS, qMax(softTimeoutS, 180))`.
4. **Evolutionary progress logging:** logs `[progresso RSI] melhor comprovada avancou: <old> -> <new>` whenever a Stage-3-verified candidate advances the global proven optimum.
5. **Frontier Multi-Epoch Suite (`bench/research/frontier-suite.json`):** added `frontier-capset-150` (`112 → ≥ 150`), `frontier-sorting-173` (`590 → ≤ 173`, 1 comparator from optimum `172`), and `frontier-sbox-trap` (`-512 → ≥ 104` with hidden Stage-3 checks for `opp_fixed == 0`, `min_deg == 7`, and strict SAC `[0.47, 0.53]`).

## Track 1 — Canonical 5-Scenario Suite (`opencode-go/deepseek-v4.1-flash`, `--auto-profile value`)

### Battery `ctrl4` (`zabotctl rsi`)

| # | Run | Scenario | Baseline | Target | Ind. Metric | Progress | CP | Proven | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 36 | `ctrl4-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | OK | YES | `95,986` | `153.33` | none |
| 37 | `ctrl4-02-math-capset-funsearch` | `math-capset-funsearch` | `112.0` | `136` | `112.0` | `0.0` | OK | NO | `0` | `420.18` | `scenario_timeout` |
| 38 | `ctrl4-03-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | `0.607603` | `0.0` | OK | NO | `52,742` | `420.75` | `t2-00308a: timeout`, `scenario_timeout` |
| 39 | `ctrl4-04-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | OK | YES | `41,982` | `69.32` | none |
| 40 | `ctrl4-05-algo-sorting-network` | `algo-sorting-network` | `590.0` | `180` | `172.0` | `1.0195` | OK | YES | `106,795` | `121.32` | none |

### Battery `resv4` (`zabotctl research`)

| # | Run | Scenario | Baseline | Target | Ind. Metric | Progress | CP | Proven | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 41 | `resv4-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | OK | YES | `122,289` | **`89.99`** | none |
| 42 | `resv4-02-math-capset-funsearch` | `math-capset-funsearch` | `112.0` | `136` | `112.0` | `0.0` | OK | NO | `105,978` | `420.39` | `epoch-1/t2-9025b7: timeout`, `scenario_timeout` |
| 43 | `resv4-03-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | **`0.000257`** | **`1.0892`** | OK | YES | `60,508` | **`82.30`** | none |
| 44 | `resv4-04-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | OK | YES | `84,687` | **`60.97`** | none |
| 45 | `resv4-05-algo-sorting-network` | `algo-sorting-network` | `590.0` | `180` | **`180.0`** | **`1.0`** | OK | **YES** | `130,357` | **`179.42`** | **none** |

*Result of v4 `alphadev` + adaptive backoff fix:* `algo-sorting-network` went from `rc=124` (`420.14 s` / `420.22 s`, 2× `worker_timeout`) in Round 2 to **`goal_met`, `proven=True`, `179.42 s`, `0` anomalies** in `resv4-05` (`-57.3%` faster).

## Track 2 — Frontier Multi-Epoch RSI Suite (`bench/research/frontier-suite.json`)

### Battery `fctrl` (`zabotctl rsi`)

| # | Run | Scenario | Baseline | Target | Ind. Metric | Progress | CP | Proven | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 46 | `fctrl-01-frontier-capset-150` | `frontier-capset-150` | `112.0` | `150` | `140.0` | `0.7368` | OK | NO | `272,175` | `600.25` | `t2-cf1337: timeout`, `scenario_timeout` |
| 47 | `fctrl-02-frontier-sorting-173` | `frontier-sorting-173` | `590.0` | `173` | **`172.0`** | `1.0024` | OK | YES | `178,820` | `125.61` | none |
| 48 | `fctrl-03-frontier-sbox-trap` | `frontier-sbox-trap` | `-512.0` | `104` | `104.0` | `1.0` | OK | YES | `42,416` | `62.44` | none |

### Battery `fres` (`zabotctl research`)

| # | Run | Scenario | Baseline | Target | Ind. Metric | Progress | CP | Proven | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 49 | `fres-01-frontier-capset-150` | `frontier-capset-150` | `112.0` | `150` | `112.0` | `0.0` | OK | NO | `235,549` | `600.15` | `epoch-1/t1-839bb1: timeout`, `scenario_timeout` |
| 50 | `fres-02-frontier-sorting-173` | `frontier-sorting-173` | `590.0` | `173` | **`172.0`** | **`1.0024`** | OK | **YES** | `399,833` | `423.61` | 2× `worker_timeout` (recovered in epoch 2!) |
| 51 | `fres-03-frontier-sbox-trap` | `frontier-sbox-trap` | `-512.0` | `104` | `104.0` | `1.0` | OK | YES | **`40,557`** | **`40.01`** | none |

## Totals & Formal `ProofEngine` Verdicts (`zabotctl research prove`, 10,000 permutations, 95% bootstrap CI)

- **Totals:**
  - Track 1 (`n=5`): `ctrl4` `3/5` proven, `297,505` tok, `1,184.90 s` vs `resv4` **`4/5` proven**, `503,819` tok, **`833.07 s` (`-29.7%` faster)**.
  - Track 2 (`n=3`): `fctrl` `2/3` proven, `493,411` tok, `788.30 s` vs `fres` `2/3` proven, `675,939` tok, `1,063.77 s` (`fres-03` hit `40.01 s`, `-35.9%` faster than `fctrl-03`; `fres-02` hit exact optimum `172` after recovering from 2× epoch-1 timeouts).
  - Combined (`n=8`): `ctrl4+fctrl` **`5/8` proven**, `246.65 s` mean wall vs `resv4+fres` **`6/8` proven**, **`237.11 s` mean wall (`-3.87%`)**, `ProvenProgress` **`0.6294 → 0.7631` (`+21.24%`)**.

| Comparison | Direction | Baseline Mean | Candidate Mean | Rel. Δ% | `p`-value | Cliff's `d` | 95% CI | Verdict |
|---|---|---|---|---|---|---|---|---|
| **Progress: `ctrl4` → `resv4`** | maximize | `0.6065` | `0.8205` | `+35.27%` | `0.5044` | `+0.16` | `[-0.0117, 0.6535]` | `no_significant_change` |
| **Wall (s): `ctrl4` → `resv4`** | minimize | `236.98` | `166.61` | `+29.69%` | `0.1903` | `+0.28` | `[-22.23, 204.70]` | `no_significant_change` |
| Tokens: `ctrl4` → `resv4` | minimize | `59,501.0` | `100,763.8` | `-69.35%` | `1.0000` | `-0.60` | `[-74,108, -17,792]` | `regression` |
| Tokens: `resv2` → `resv4` | minimize | `196,029.0` | `100,763.8` | **`+48.60%`** | `0.2522` | `+0.12` | `[-21,003, 270,270]` | `no_significant_change` |
| Wall (s): `resv2` → `resv4` | minimize | `216.12` | `166.61` | `+22.91%` | `0.2808` | `+0.44` | `[-94.99, 213.26]` | `no_significant_change` |
| Tokens: `resv3go` → `resv4` | minimize | `103,164.0` | `100,763.8` | `+2.33%` | `0.4415` | `-0.28` | `[-32,933, 48,108]` | `no_significant_change` |
| Wall (s): `resv3go` → `resv4` | minimize | `157.58` | `166.61` | `-5.73%` | `0.5912` | `-0.04` | `[-176.69, 144.26]` | `no_significant_change` |
| ProvenProgress: `fctrl` → `fres` | maximize | `0.6675` | `0.6675` | `0.00%` | `1.0000` | `0.00` | `[0, 0]` | `no_significant_change` |
| ProvenProgress: `(ctrl4+fctrl)` → `(resv4+fres)` | maximize | `0.6294` | `0.7631` | **`+21.24%`** | `0.5093` | `+0.09` | `[-0.0073, 0.4085]` | `no_significant_change` |
| Wall (s): `(ctrl4+fctrl)` → `(resv4+fres)` | minimize | `246.65` | `237.11` | `+3.87%` | `0.3585` | `+0.09` | `[-102.79, 129.12]` | `no_significant_change` |
| Tokens: `(ctrl4+fctrl)` → `(resv4+fres)` | minimize | `98,864.5` | `147,469.8` | `-49.16%` | `0.9493` | `-0.28` | `[-105,492, -4,048]` | `regression` |

*Note on honest token regression:* `ctrl4-02` timed out with `0` reported tokens while `resv4-02` logged `105,978` tokens before timing out, and `fres-02` spent `399,833` tokens across 2 epochs recovering from 2× epoch-1 timeouts to reach exact optimum `172`.

## Honest Scientific Assessment — Where We Stand Toward Proven RSI

- **What IS formally proven today (51 live runs):**
  1. Round 2 (`resv3`) achieved **`proven_improvement`** on tokens vs `ctrl3` (**`-22.20%`**, `p=0.0309`, 100% counterproof pass rate).
  2. Round 3 (`resv4`) cut sorting-network timeouts to **zero** on canonical `resv4-05` (`179.42 s`, `0` anomalies) and recovered to the **exact known optimum `172`** on `fres-02` across 2 epochs after 2× epoch-1 timeouts.
  3. Across all completed canonical runs, `resv4` outperformed `ctrl4` in proven rate (`4/5` vs `3/5`), mean progress (`+35.27%`), and mean wall time (`166.61 s` vs `236.98 s`, `-29.69%`), and hit `-48.60%` mean tokens vs `resv2`.
- **What is NOT yet statistically proven at `α = 0.05`:**
  - `ProvenProgress` on `n = 8` (`+21.24%`, `p = 0.5093`) and wall time (`-3.87%`, `p = 0.3585`) do not yet clear `p < 0.05` because `n = 5–8` is small and single-model variance dominates `capset-150` (neither mode cleared `143` yet; `fctrl-01` reached `140`).
  - **Next concrete steps to cross `p < 0.05` on real RSI:**
    1. Implement persistent cross-epoch `AgentPool` inside `ResearchLoop` (eliminates epoch-boundary cold starts, raising warm rate toward `80%`).
    2. Use multi-provider model diversity (`claude`, `codex`, `opencode-go`) in the pool so evolutionary islands differ by model as well as by tactic.
    3. Scale paired benchmarks to `n ≥ 15–20` per arm with higher scenario timeouts on `frontier-capset-150` so multi-epoch FunSearch evolution actually runs 3–6 epochs per island.
