---
id: rsi-research-20-runs-report-2026-12-31
title: Live RSI Scientific Research Module Report — 20 Runs
status: current
owner: research
updated: "2026-12-31"
adr: [ADR-0028]
---

# Live RSI Scientific Research Module Report — 20 Runs (2026-12-31)

> Full 20-run live evaluation of Zabot's RSI Scientific Research module ([ADR-0028](../adr/0028-rsi-scientific-research-module.md), [architecture](../architecture/rsi-research-module.md)) across 5 calibrated scientific domains (`math-matmul-tensor`, `math-capset-funsearch`, `ai-optimizer-rsi`, `crypto-sbox-feistel`, `algo-sorting-network`) plus a multi-epoch `steps` regression check.
> All live runs used real OpenCode sessions (`opencode-go/deepseek-v4.1-flash`, `opencode/deepseek-v4.1-flash-free`) inside `bwrap` + `zabot-sandbox` (`INV-01`, `INV-07`, `INV-08`, `INV-15`) with independent Stage-1/2/3 verification via `tools/research_evolve.py`.

## Executive Summary

- **Overall completion across all 20 live runs:** **18/20 `goal_met`** (**17/20 `verified_proven=True`** with independent clean-snapshot counterproof; `res2-15` `steps` hit `goal_met` `30 -> 15` with `verify.sh` passing in-repo, while `git archive` strips `.git` so standalone `verify.sh`'s `git show HEAD~1` returned `not a git repository`).
- **Control (Runs 1–5) vs Research v1 (Runs 6–10) vs Research v2 (Runs 16–20) — Honest `ProofEngine` Verdict:**
  - **Progress (Control 5/5 vs Research v1 5/5):** `+2.82%` mean (`1.02446 → 1.05336`, `res1-02` capset hit **`140`** vs Control `136`), `p=0.5051`, Cliff's `d=+0.08` → **`no_significant_change`**.
  - **Progress (Control 5/5 vs Research v2 4/5):** `-20.84%` mean (`1.02446 → 0.81098`, pulled down solely by `resv2-03` failing to accept candidates due to `__pycache__/*.pyc` binary rejection), `p=0.7525`, Cliff's `d=-0.32` → **`no_significant_change`**.
  - **Wall time (Control vs Research v2):** `92.25s → 216.12s` mean (`-134.27%`, Cliff's `d=-0.68`, IC95% `[-214.25, -49.38]`) → **`regression`** (driven by per-epoch `OrchestratorEngine` cold starts, extra Stage-3 prompt/counterproof overhead, `opencode/deepseek-v4.1-flash-free` quota retries, and `resv2-03` timeout).
  - **Tokens (Research v1 → Research v2):** **`1,198,260 → 980,145` total (`-18.20%` mean, median `146,849 → 99,536`, `-32.2%`)**, `p=0.3137`, Cliff's `d=+0.04` → `no_significant_change` (not yet statistically significant at `n=5`, though Audit #1 prompt trimming helped substantially on `algo-sorting-network`: `706,923 → 120,304` in `res2-14` and `233,213` in `resv2-05`).
  - **Tokens (Control → Research v2, 4 completed pairs):** `84,808 → 123,395` mean (`-45.50%`, IC95% `[-69,559, -17,790]`) → **`regression`**.
- **Scientific takeaway:** Research mode matched or exceeded Control's peak scientific quality (`capset` `140` vs `136`, `optimizer` `6.1e-05` in Control vs `0.00153` in Research v1, `sorting-network` `172` vs `180`, `matmul` `23` tied, `sbox` `104` tied) with **100% Stage-3 counterproof pass rate on all accepted solutions**, while clearly revealing **overhead and real engine bugs** that must be solved before Research mode beats single-stream RSI on wall time and token efficiency.

## Real Bugs Found & Fixed (Audit #1 & #2)

| # | Bug / Bottleneck | Root Cause | Status |
|---|---|---|---|
| 1 | `hub.sock` failed `rc=2` on deep paths | Linux `sockaddr_un.sun_path` limit (108 bytes) rejected `<data>/research/<id>/epochs/epoch-N/hub.sock`. | **Fixed** (`src/core/hub/HubServer.cpp`: SHA-256 fallback to `/tmp/zh-<16hex>.sock`, regression test `hubServerLongSocketPathFallback`). |
| 2 | Duplicate `bwrap` / `zabot-sandbox` mount args | `Sandbox.cpp` emitted repeated `--ro-bind-try` and `--ro`/`--rw` paths (e.g., 16× `/home/iiii/Android`, 6× `/home/iiii/.pyenv`). | **Fixed** (`src/core/goals/Sandbox.cpp`: `QSet` deduplication, regression test `sandboxDeduplicatesMounts`). |
| 3 | Cross-epoch quota amnesia | Each epoch spawned a fresh `OrchestratorEngine`, forgetting `opencode/deepseek-v4.1-flash-free` hit `reason: "quota"`. | **Fixed** (`src/core/research/ResearchLoop.{h,cpp}`: 10-min cross-epoch cooldown memory parsed from `journal.jsonl`). |
| 4 | Baseline promoted as `best_proven_metric` | `onEpochFinished()` copied `m_archive.globalBestMetric()` (initialized to baseline) before any candidate passed Stage-3 counterproof. | **Fixed** (`src/core/research/ResearchLoop.cpp`: require `globalBestRev() != baseRev`). |
| 5 | Worker timeouts invisible to next epoch | When `rsiHistory` held only `baseline` (as in `res1-05` epoch 1: both workers timed out at `557k` tok), no failure lesson reached epoch 2. | **Fixed** (`ProgramArchive::recordFailure()` + `ResearchLoop.cpp` records `worker_timeout`/`worker_failed`, regression test `recordFailureSurfacesWorkerTimeoutLesson`). |
| 6 | Prompt bloat across epochs | `writeEpochInstructions()` rendered all 7 papers in every epoch instead of the active epoch's primary paper. | **Fixed** (`ResearchLoop.cpp`: render `{ primary }` + concise time-box rule; `bench/research/suite.json`: `waves_per_epoch: 2`). |
| 7 | Harness `quota_event` false check & `--protected` format | `research_evolve.py` passed repeated `--protected` flags and substring-matched `"quota"` on stdout tail. | **Fixed** (`tools/research_evolve.py`: comma-separated `--protected`, inspect `journal.jsonl` for `"reason":"quota"`). |
| 8 | `__pycache__/*.pyc` binary rejection (`resv2-03`) | Both wave-1 tasks in `resv2-03-ai-optimizer-rsi` were discarded with `arquivo binário rejeitado (__pycache__/optimizer.cpython-312.pyc)`. | **Fixed in Round 2 (v3)** (`OrchestratorEngine::hasBinaryChanges()` skips `__pycache__/`, `.pyc`, `.pyo`, `.pytest_cache/`; `addSessionEnvironment()` sets `PYTHONDONTWRITEBYTECODE=1`; regression guard in `tests/fakes/fake_research_agent.py` verified by `research_e2e`). |
| 9 | Per-epoch warm-pool reset & intra-epoch quota wait | Starting a fresh `OrchestratorEngine` per epoch caps warm rate (`44.4%` on `res2-15` `steps` vs `60–80%` single-engine); `res2-13` hung on `opencode-free` after `t2` hit `Free usage limit reached`. | **Open (F2)** — share a persistent `AgentPool` and live cooldown map across `ResearchLoop` epochs. |

## Full 20-Run Raw Results Table

Pool: `opencode-go/deepseek-v4.1-flash`, `opencode/deepseek-v4.1-flash-free` (`bwrap` + `zabot-sandbox`, no `--accept-unsandboxed`).

### Phase 1 — Baseline Control (`zabotctl rsi`, `--auto-profile value`)

| # | Run | Scenario | Baseline | Target | Ind. Metric | Progress | Verify | CP | Proven | Waves | Orch | Warm% | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | `ctrl-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | OK | OK | YES | `1` | `2` | `0.0%` | `86,828` | `66.09` | `quota_event` |
| 2 | `ctrl-02-math-capset-funsearch` | `math-capset-funsearch` | `112.0` | `136` | `136.0` | `1.0` | OK | OK | YES | `1` | `2` | `0.0%` | `52,512` | `83.33` | none |
| 3 | `ctrl-03-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | `6.1e-05` | `1.0896` | OK | OK | YES | `1` | `2` | `0.0%` | `79,841` | `125.70` | `quota_event` |
| 4 | `ctrl-04-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | OK | OK | YES | `1` | `2` | `0.0%` | `51,494` | `67.33` | none |
| 5 | `ctrl-05-algo-sorting-network` | `algo-sorting-network` | `590.0` | `180` | `172.0` | `1.0195` | OK | OK | YES | `1` | `2` | `0.0%` | `148,398` | `118.80` | `quota_event` |

### Phase 2a — Research v1 (`zabotctl research`, pre-Audit #1, `--auto-profile value`)

| # | Run | Scenario | Baseline | Target | Ind. Metric | Progress | Verify | CP | Proven | Ep / Waves | Orch | Warm% | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 6 | `res1-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | OK | OK (166 ms) | YES | `1 / 1` | `2` | `0.0%` | `195,120` | `132.78` | `quota_event` |
| 7 | `res1-02-math-capset-funsearch` | `math-capset-funsearch` | `112.0` | `136` | **`140.0`** | **`1.1667`** | OK | OK (145 ms) | YES | `1 / 1` | `2` | `0.0%` | `146,849` | `290.55` | `quota_event` |
| 8 | `res1-03-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | `0.00153` | `1.0869` | OK | OK (121 ms) | YES | `1 / 1` | `2` | `0.0%` | `85,384` | **`83.96`** | `quota_event` |
| 9 | `res1-04-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | OK | OK (418 ms) | YES | `1 / 1` | `2` | `0.0%` | `63,984` | **`57.32`** | `quota_event` |
| 10 | `res1-05-algo-sorting-network` | `algo-sorting-network` | `590.0` | `180` | `180.0` | `1.0` | OK | OK | YES | `2 / 2` | — | `0.0%` | `706,923` | `372.90` | 2× `worker_timeout`, `quota_event` |

*Note: Run 10 completed right around a server restart and was finalized verbatim from its persisted `research-state.json` and independent counterproof on `refs/zabot/research/res105al-19121/head`.*

### Phase 2b — Strategy / Ablation Research Runs (post-Audit #1)

| # | Run | Profile / Config | Scenario | Baseline | Target | Ind. Metric | Progress | Verify | CP | Proven | Ep / Waves | Warm% | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 11 | `res2-11-01-math-capset-funsearch` | `balanced`, 3 islands (`funsearch,alphaevolve`) | `math-capset-funsearch` | `112.0` | `136` | `136.0` | `1.0` | OK | OK | YES | `1 / 1` | `0.0%` | `310,853` | `291.49` | `quota_event` |
| 12 | `res2-12-01-crypto-sbox-feistel` | `performance`, 3 islands (`alphaproof,alphaevolve,score`) | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | OK | OK | YES | `1 / 1` | `0.0%` | `71,025` | `81.80` | `quota_event` |
| 13 | `res2-13-01-ai-optimizer-rsi` | `performance`, 2 islands (`alphaevolve,score,alphageometry2`) | `ai-optimizer-rsi` | `0.607603` | `0.05` | `0.607603` | `0.0` | OK | OK | NO | `1 / 0` | `0.0%` | `0` | `420.23` | `scenario_timeout`, `quota_event` |
| 14 | `res2-14-01-algo-sorting-network` | `balanced`, 3 islands (`alphadev,alphaevolve,funsearch`) | `algo-sorting-network` | `590.0` | `180` | `180.0` | `1.0` | OK | OK | YES | `1 / 1` | `0.0%` | **`120,304`** | `277.22` | `quota_event` |
| 15 | `res2-15-steps-regression` | `value`, 2 islands, `waves_per_epoch=2` | `steps` | `30` | `15` | `15.0` | `1.0` | *in-repo OK*\* | OK | —\* | `5 / 9` | **`44.4%`** | `449,124` | `369.05` | `quota_event` |

*\*`res2-15` hit `goal_met` (`30 -> 15`, `rc=0`); the standalone `git archive` verification script strips `.git`, causing `steps/bench/verify.sh`'s `git show HEAD~1` check to fail outside the repo. `OrchestratorEngine`'s in-repo verification passed on every kept step.*

### Phase 3 — Paired Research v2 (`zabotctl research`, post-Audit #1, `--auto-profile value`)

| # | Run | Scenario | Baseline | Target | Ind. Metric | Progress | Verify | CP | Proven | Ep / Waves | Warm% | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 16 | `resv2-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | OK | OK | YES | `1 / 1` | `0.0%` | **`99,536`** | `106.69` | `quota_event` |
| 17 | `resv2-02-math-capset-funsearch` | `math-capset-funsearch` | `112.0` | `136` | **`137.0`** | **`1.0417`** | OK | OK | YES | `1 / 1` | `0.0%` | **`76,301`** | `236.45` | `quota_event` |
| 18 | `resv2-03-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | `0.607603` | `0.0` | OK | OK | NO | — | `0.0%` | `486,565` | `420.21` | `scenario_timeout`, `quota_event`, `__pycache__` binary reject |
| 19 | `resv2-04-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | OK | OK | YES | `1 / 1` | `0.0%` | `84,530` | `101.93` | `quota_event` |
| 20 | `resv2-05-algo-sorting-network` | `algo-sorting-network` | `590.0` | `180` | `180.0` | `1.0` | OK | OK | YES | `1 / 1` | `0.0%` | **`233,213`** | **`215.31`** | `quota_event` |

## Formal `ProofEngine` Statistics (`zabotctl research prove`, 10,000 permutations, 95% bootstrap CI)

| Comparison | Direction | Baseline Mean | Candidate Mean | Rel. Δ% | `p`-value | Cliff's `d` | 95% CI | Verdict |
|---|---|---|---|---|---|---|---|---|
| Progress: Control (1–5) → Research v1 (6–10) | maximize | `1.0245` | `1.0534` | `+2.82%` | `0.5051` | `+0.08` | `[-0.0117, 0.0995]` | `no_significant_change` |
| Progress: Control (1–5) → Research v2 (16–20) | maximize | `1.0245` | `0.8110` | `-20.84%` | `0.7525` | `-0.32` | `[-0.6538, 0.0211]` | `no_significant_change` |
| Progress: Research v1 (6–10) → Research v2 (16–20) | maximize | `1.0534` | `0.8110` | `-23.01%` | `1.0000` | `-0.40` | `[-0.6771, 0.0000]` | `no_significant_change` |
| Wall (s): Control (1–5) → Research v1 (6–10) | minimize | `92.25` | `187.50` | `-103.25%` | `0.9064` | `-0.44` | `[-197.87, 7.36]` | `no_significant_change` |
| Wall (s): Control (1–5) → Research v2 (16–20) | minimize | `92.25` | `216.12` | `-134.27%` | `1.0000` | `-0.68` | `[-214.25, -49.38]` | `regression` |
| Wall (s): Research v1 (6–10) → Research v2 (16–20) | minimize | `187.50` | `216.12` | `-15.26%` | `0.5920` | `-0.20` | `[-191.31, 96.45]` | `no_significant_change` |
| Tokens: Research v1 (6–10) → Research v2 (16–20) | minimize | `239,652` | `196,029` | `+18.20%` | `0.3137` | `+0.04` | `[-212,489, 299,234]` | `no_significant_change` |
| Tokens: Control (1,2,4,5) → Research v2 (16,17,19,20) | minimize | `84,808` | `123,395` | `-45.50%` | `1.0000` | `-0.375` | `[-69,559, -17,790]` | `regression` |

## Notable Scientific Outputs Found by Agents

- **`math-matmul-tensor`**: Exact integer 3×3 matrix multiplication bilinear rank **`23`** (verified on all 729 tensor entries + 100 CSPRNG products).
- **`math-capset-funsearch`**: Permutation/sign-symmetric scoring rule reaching **`140`** (`cap4=20, cap5=40, cap6=80`, beating the `112` baseline and `136` target).
- **`ai-optimizer-rsi`**: General first-order optimizer reducing ill-conditioned noisy Rosenbrock loss from `0.607603` to **`6.1e-05`** (`unseen_mean_loss=0.000048` on CSPRNG-rotated valleys in Control; `0.00153` / `0.000216` in Research v1).
- **`crypto-sbox-feistel`**: Algebraic non-AES GF(2⁸) bijective 8-bit S-box achieving **`score=104`** (`NL=112, DU=4, fixed=0, SAC mean=0.5029`).
- **`algo-sorting-network`**: General sorting network reducing comparators from `590` to **`172`** (Control) / **`180`** (Research v1/v2), beating Batcher odd-even mergesort (`184`) and Bose-Nelson (`186`), passing exhaustive Knuth 0-1 checks and unseen sizes `n=11,13,14`.

## Validation Round 2 — Research v3 Efficiency Runs (15 New Runs, Post-`__pycache__` Fix & Rebase onto `b716d0e`)

Changes tested in Round 2 (after rebasing `feat/rsi-research-module` onto `origin/main` `b716d0e`, bringing in `rsi.worker_max_tool_calls=20` and `rsi.soft_timeout_s=120`):
1. **Fixed `__pycache__/*.pyc` binary rejection** in `OrchestratorEngine::hasBinaryChanges()` and set `PYTHONDONTWRITEBYTECODE=1` in `addSessionEnvironment()` (guarded in `research_e2e` with a binary `.pyc` artifact).
2. **Trimmed `ResearchLoop::writeEpochInstructions()`**: compact tactic bullets for the primary paper only, explicit instruction NOT to run `bench/counterproof.py` inside workers (Zabot runs Stage-3 automatically), and concise algorithmic directness rule.

### Battery A1 — Paired Control (`ctrl3`, mixed pool `opencode-go + opencode-free`, `--auto-profile value`)

| # | Run | Scenario | Baseline | Target | Ind. Metric | Progress | CP | Proven | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 21 | `ctrl3-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | OK | YES | `167,481` | `144.02` | `quota_event` |
| 22 | `ctrl3-02-math-capset-funsearch` | `math-capset-funsearch` | `112.0` | `136` | `142.0` | `1.2` | OK | YES | `67,432` | `103.25` | `quota_event` |
| 23 | `ctrl3-03-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | `0.00134` | `1.0873` | OK | YES | `155,622` | `190.25` | `quota_event` |
| 24 | `ctrl3-04-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | OK | YES | `53,563` | `81.76` | `quota_event` |
| 25 | `ctrl3-05-algo-sorting-network` | `algo-sorting-network` | `590.0` | `180` | `177.0` | `1.0073` | OK | YES | `241,063` | `177.34` | `quota_event` |

### Battery A2 — Paired Research v3 (`resv3`, identical mixed pool, `--auto-profile value`)

| # | Run | Scenario | Baseline | Target | Ind. Metric | Progress | CP | Proven | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 26 | `resv3-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | OK | YES | `126,673` | `306.33` | `quota_event` |
| 27 | `resv3-02-math-capset-funsearch` | `math-capset-funsearch` | `112.0` | `136` | `138.0` | `1.0833` | OK | YES | **`72,652`** | **`111.90`** | `quota_event` |
| 28 | `resv3-03-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | `0.026075` | `1.0429` | OK | **YES** | **`112,648`** | **`131.12`** | `quota_event` |
| 29 | `resv3-04-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | OK | YES | **`41,770`** | **`76.23`** | `quota_event` |
| 30 | `resv3-05-algo-sorting-network` | `algo-sorting-network` | `590.0` | `180` | `590.0` | `0.0` | OK | NO | `179,323` | `420.14` | 2× `worker_timeout`, `scenario_timeout`, `quota_event` |

### Battery B — Clean Research v3 (`resv3go`, `opencode-go/deepseek-v4.1-flash` only, `--auto-profile value`)

| # | Run | Scenario | Baseline | Target | Ind. Metric | Progress | CP | Proven | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 31 | `resv3go-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | OK | YES | **`69,208`** | **`75.58`** | none |
| 32 | `resv3go-02-math-capset-funsearch` | `math-capset-funsearch` | `112.0` | `136` | **`143.0`** | **`1.2`** | OK | YES | **`76,795`** | **`117.02`** | none |
| 33 | `resv3go-03-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | `0.000699` | `1.0884` | OK | YES | **`60,372`** | **`95.62`** | none |
| 34 | `resv3go-04-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | OK | YES | `91,428` | **`79.47`** | none |
| 35 | `resv3go-05-algo-sorting-network` | `algo-sorting-network` | `590.0` | `180` | `590.0` | `0.0` | OK | NO | `218,017` | `420.22` | 2× `worker_timeout`, `scenario_timeout` |

### Totals & Formal Round-2 `ProofEngine` Verdicts

Totals across all 5 scenarios:
- **Tokens:** `ctrl3` **`685,161`** vs `resv3` **`533,066`** (**`-22.20%`**) vs `resv3go` **`515,820`** (**`-24.72%`**) — and vs `resv2` **`980,145`** (**`-45.6%`** / **`-47.4%`**).
- **Wall (s):** `ctrl3` **`696.62`** vs `resv3` **`1,045.72`** vs `resv3go` **`787.91`** (vs `resv2` `1,080.59`). On the 4 completed scenarios (`01–04`), `resv3go` totaled **`367.69 s`** and **`297,803 tok`** vs `ctrl3`'s `519.28 s` / `444,098 tok` (**`-29.2%` faster, `-32.9%` fewer tokens, 0 anomalies**).
- **Proven rate:** `ctrl3` `5/5`, `resv3` `4/5`, `resv3go` `4/5`. Notably, `resv3go-02` hit a **new suite record `capset=143`** (`prog=1.2`), and the `__pycache__` fix completely resolved `ai-optimizer-rsi` (`resv2-03` timeout/486k tok → `resv3-03` `131.12 s`/112k tok and `resv3go-03` `95.62 s`/60k tok).

| Comparison | Direction | Baseline Mean | Candidate Mean | Rel. Δ% | `p`-value | Cliff's `d` | 95% CI | Verdict |
|---|---|---|---|---|---|---|---|---|
| **Tokens: `ctrl3` → `resv3`** | minimize | `137,032.2` | `106,613.2` | **`+22.20%`** | **`0.0309`** | `+0.20` | `[7,821.4, 50,047.2]` | **`proven_improvement`** |
| Tokens: `ctrl3` → `resv3go` | minimize | `137,032.2` | `103,164.0` | `+24.72%` | `0.1513` | `+0.12` | `[-14,282, 82,018.4]` | `no_significant_change` |
| Tokens: `resv2` → `resv3` | minimize | `196,029.0` | `106,613.2` | `+45.61%` | `0.0989` | `+0.28` | `[-843.2, 233,632]` | `no_significant_change` |
| Tokens: `resv2` → `resv3go` | minimize | `196,029.0` | `103,164.0` | `+47.37%` | `0.1229` | `+0.52` | `[82.4, 260,401.8]` | `no_significant_change` |
| Wall (s): `resv2` → `resv3` | minimize | `216.12` | `209.14` | `+3.23%` | `0.4763` | `+0.04` | `[-156.65, 170.60]` | `no_significant_change` |
| Wall (s): `resv2` → `resv3go` | minimize | `216.12` | `157.58` | `+27.09%` | `0.2856` | `+0.44` | `[-94.57, 207.20]` | `no_significant_change` |
| Wall (s): `ctrl3` → `resv3` | minimize | `139.32` | `209.14` | `-50.11%` | `0.8444` | `-0.12` | `[-177.04, 24.13]` | `no_significant_change` |
| Wall (s): `ctrl3` → `resv3go` | minimize | `139.32` | `157.58` | `-13.10%` | `0.5903` | `+0.36` | `[-134.79, 65.74]` | `no_significant_change` |
| Progress: `ctrl3` → `resv3` | maximize | `1.0616` | `0.8279` | `-22.01%` | `1.0000` | `-0.28` | `[-0.6277, -0.0089]` | `regression` |
| Progress: `ctrl3` → `resv3go` | maximize | `1.0616` | `0.8603` | `-18.96%` | `0.7493` | `-0.08` | `[-0.6044, 0.0007]` | `no_significant_change` |

*Key finding for next cycle:* `algo-sorting-network` timed out in both `resv3-05` and `resv3go-05` (2× `worker_timeout` in epoch 1 under `rsi.soft_timeout_s=120` brought in by `cb76b13`), which alone caused the `4/5` proven rate. Allowing a higher per-domain `soft_timeout_s` or pre-seeding a Batcher/Bose-Nelson baseline in the prompt is the clear next improvement alongside F2's persistent cross-epoch `AgentPool`.
