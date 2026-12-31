---
id: ADR-0028
title: RSI scientific research module grounded in Google DeepMind papers with Stage-3 counterproof
status: accepted
date: 2026-12-31
related: [ADR-0003, ADR-0004, ADR-0005, ADR-0008, ADR-0010, ADR-0015, ADR-0017, ADR-0027, INV-01, INV-02, INV-04, INV-07, INV-08, INV-10, INV-13, INV-14, INV-15]
supersedes: null
---

# ADR-0028 — RSI scientific research module grounded in Google DeepMind papers

## Context
- ADR-0027 introduced Zabot's dynamic RSI loop (`zabotctl rsi`) over a declarative multi-provider model pool, optimizing a single repo metric wave by wave.
- Scientific discovery and algorithmic research (mathematics, AI optimization, cryptography, low-level algorithms) require capabilities beyond single-stream hill climbing:
  1. **Grounded methodological diversity** from peer-reviewed AI-for-science literature (specifically Google DeepMind's FunSearch, AlphaEvolve, AlphaTensor, AlphaDev, AlphaGeometry 2, AlphaProof, and SCoRe).
  2. **Population diversity and anti-premature-convergence**, via evolutionary islands, MAP-Elites behavioral cells, cross-island lemma sharing, and periodic reset of stagnated islands.
  3. **Falsification-first rigor (Stage-3 Counterproof)** executed on a clean `git archive` snapshot inside a network-isolated `bwrap` + `zabot-sandbox` container so cheats, hardcoded lookup tables, overfitting, and non-generalizing heuristics cannot be promoted as proven discoveries.
  4. **Formal statistical proof (`ProofEngine`)** comparing baseline vs candidate series with permutation testing, bootstrap confidence intervals, Cliff's delta, Cohen's d, and a mandatory counterproof gate.
  5. **Strict invariant compliance**: all agent reasoning still executes inside native ACP agents (`INV-01`), zero edits to frozen `ui/qml/` (`INV-02`), event-driven asynchronous execution (`INV-04`, `INV-10`), sandboxed counterproof (`INV-07`, `INV-08`), PT-BR CLI/prompt output with English code/docs (`INV-13`), and temporary `ZABOT_DATA_DIR` isolation (`INV-15`).

## Decision
Add a dedicated C++ research module under `src/core/research/` (linked into `zabotorch`) and the `zabotctl research` CLI namespace (`src/tools/zabotctl/ResearchCommands.{h,cpp}`):

1. **`PaperCatalog.{h,cpp}`**:
   - Curated built-in catalog of 7 verified Google DeepMind papers:
     - `funsearch` (Romera-Paredes et al., *Nature* 625, 2024, `doi:10.1038/s41586-023-06924-6`)
     - `alphaevolve` (Novikov et al., *arXiv:2506.13131*, 2025)
     - `alphatensor` (Fawzi et al., *Nature* 610, 2022, `doi:10.1038/s41586-022-05172-4`)
     - `alphadev` (Mankowitz et al., *Nature* 618, 2023, `doi:10.1038/s41586-023-06004-9`)
     - `alphageometry2` (Chervonyi, Trinh et al., *arXiv:2502.03544*, 2025)
     - `alphaproof` (Hubert et al., *Nature*, 2025, `doi:10.1038/s41586-025-09833-y`)
     - `score` (Kumar et al., *arXiv:2409.12917*, 2024)
   - Supports domain filtering (`math`, `ai`, `crypto`, `algorithms`, `general`), explicit paper selection, and custom JSON catalog extensions (`--papers-file`).
2. **`ProgramArchive.{h,cpp}`**:
   - Multi-island population database with MAP-Elites cells keyed by `(island, complexityBucket, tacticFamily)`.
   - FunSearch temperature-weighted softmax elite sampling, AlphaGeometry 2 SKEST cross-island lemma sharing, AlphaEvolve/SCoRe failure memory (including `counterproof` and `worker_timeout`/`worker_failed` lessons via `recordFailure()`), weak-island reset, and atomic `QSaveFile` JSON persistence.
   - Only candidates with `verified && counterproofPassed` can become island/global proven best.
3. **`ProofEngine.{h,cpp}`**:
   - Deterministic seeded PRNG (`std::mt19937_64`) 10,000-iteration permutation/sign test, 95% bootstrap CI, Cliff's delta, Cohen's d, and counterproof pass-rate falsification gate returning `proven_improvement | no_significant_change | regression | counterproof_falsified`.
4. **`ResearchLoop.{h,cpp}`**:
   - Event-driven `QObject` orchestrating epochs across islands via `OrchestratorEngine` and running asynchronous Stage-3 Counterproof over a clean `git archive` snapshot inside `bwrap --unshare-net` + `zabot-sandbox` with read-only protected paths.
   - Persists `research-state.json`, `archive.json`, `research-journal.jsonl`, and watches `control/stop`.
   - Carries cross-epoch quota cooldown memory (`m_profileCooldownUntilMs`) so exhausted pool profiles are skipped on subsequent epochs when healthy profiles exist.
   - Renders only the active epoch's primary paper in `instructions-epoch-N.md` to keep prompts focused and compact, and never promotes an unimproved baseline into `best_proven_metric`.
5. **Supporting fixes discovered during live validation**:
   - `HubServer::start()` falls back to `/tmp/zh-<sha256-16hex>.sock` when a run's `hub.sock` path exceeds Linux `sockaddr_un.sun_path` (108 bytes).
   - `goals::sandbox::wrap()` deduplicates `--ro-bind-try` and `zabot-sandbox` `--ro`/`--rw` paths via `QSet`.
6. **Scientific benchmark suite and harness**:
   - `bench/research/` (5 calibrated scenarios: `math-matmul-tensor`, `math-capset-funsearch`, `ai-optimizer-rsi`, `crypto-sbox-feistel`, `algo-sorting-network`), each with Stage-1 unit tests, Stage-2 metric evaluator, and Stage-3 adversarial counterproof.
   - `tools/research_evolve.py` automates paired Control (`zabotctl rsi`) vs Research (`zabotctl research`) runs with independent verification and calls `zabotctl research prove`.

## Consequences
- **Positive:**
  - Native ACP agents gain structured DeepMind-inspired exploration, persistent cross-island diversity, failure-aware retry lessons, and tamper-resistant adversarial counterproof without calling any external LLM API directly.
  - Deep nested run directories no longer crash on `sun_path >= 108` bytes, and sandbox mount deduplication cuts argv bloat and redundant Landlock rules.
- **Trade-offs / Follow-up:**
  - Starting a fresh `OrchestratorEngine` per epoch resets warm ACP slots on epoch boundaries (observed `44.4%` warm rate on multi-epoch `steps`); sharing a persistent `AgentPool` across `ResearchLoop` epochs is deferred to F2.
  - `ResearchLoop` currently reads quota cooldowns at epoch completion; intra-epoch live cooldown sharing across parallel tasks remains future work.
  - **Round-2 update (2026-12-31):** Fixed `__pycache__/*.pyc` binary rejection in `OrchestratorEngine::hasBinaryChanges()` (plus `PYTHONDONTWRITEBYTECODE=1` in `addSessionEnvironment()`) and trimmed `ResearchLoop::writeEpochInstructions()` to avoid redundant worker counterproof runs. Across 15 new live runs, `resv3` achieved a formally proven **`-22.20%` token reduction vs `ctrl3`** (`p=0.0309`, `proven_improvement`), and `resv3go` dropped total tokens `-47.4%` vs `resv2` with `0` anomalies on the 4 completed scenarios (`capset` record `143`).
  - **Round-4 / v5 update (2026-12-31):** Implemented persistent cross-epoch `AgentPool` (F2: `AgentPool::clearIdleCallbacks()`, `OrchestratorEngine::Options::sharedPool/sharedIdleSlots/sharedHubSocketPath`, clean shutdown/slot release in `ResearchLoop`), per-island multi-model rotation (`Strategy::Rotate` across rotated `roleOrder`), and `frontier-capset-150` `max_waves: 8`. Across `n = 15` matched live pairs (30 runs, **81 cumulative**) using 3 diverse `opencode-go` models (`deepseek-v4.1-flash`, `claude-haiku-5-5`, `muse-ember-1.1`), canonical runs reached **`20/20` (`100%`) proven**, Research achieved **`15/15` (`100%`) counterproof pass** (catching `fctrl5-05-sboxtrap` `opp_fixed=2`), all `8/8` post-epoch-1 starts retained live warm workers (`0` leftover slots), and `fctrl5-02` set a new `capset` record of **`145`**. Paired `ProofEngine` tests honestly surfaced `regression` on `raw_progress` (`-2.65%`) and `wall_s` (`-79.36%`) caused by `maxSlots = 2` evicting warm workers during 3-model blind rotation, guiding v6 toward `maxSlots >= profiles.size()` and island-biased `Auto` routing ([report](../benchmarks/2026-12-31-rsi-research-v5-multi-model-proof-report.md)).
