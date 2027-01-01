---
id: rsi-research-module
title: RSI Scientific Research Module
status: current
owner: research
updated: 2027-01-01
adr: [ADR-0028]
---

# RSI Scientific Research Module (`src/core/research/`)

> Grounded in Google DeepMind AI-for-science literature ([ADR-0028](../adr/0028-rsi-scientific-research-module.md)), built on top of `OrchestratorEngine` ([ADR-0027](../adr/0027-dynamic-rsi-loop-and-model-pool.md)) with zero LLM API calls inside Zabot (`INV-01`), zero changes to `ui/qml/` (`INV-02`), and network-isolated Stage-3 adversarial counterproof (`INV-07`, `INV-08`).

## Architecture Overview

```text
zabotctl research start
        │
        ▼
  ResearchLoop (QObject, event-driven)
   ├─ PaperCatalog       ── 8 verified Google DeepMind papers (+ custom JSON)
   ├─ ProgramArchive     ── multi-island MAP-Elites + FunSearch softmax + SKEST + failure memory
   ├─ Cross-epoch quota  ── skips exhausted profiles across epochs when healthy pool members exist
   ├─ Persistent pool    ── shares warm AgentPool & locked slots across epochs (F2), rotates models per island
   ├─ OrchestratorEngine ── native ACP agents in bwrap + zabot-sandbox (per-epoch waves_per_epoch)
   └─ Stage-3 Counterproof
        └─ git archive snapshot -> bwrap --unshare-net + zabot-sandbox (read-only protected paths)
                │
                ▼
         ProofEngine     ── 10,000-iter unpaired permutation test by default (--paired opt-in),
                            95% bootstrap CI, Cliff's d, Cohen's d,
                            counterproof falsification gate (zabotctl research prove)
```

## Components

| File | Responsibility |
|---|---|
| `src/core/research/PaperCatalog.{h,cpp}` | Built-in catalog of 8 verified Google DeepMind papers (`funsearch`, `alphaevolve`, `alphatensor`, `alphadev`, `alphazero`, `alphageometry2`, `alphaproof`, `score`), domain filtering, custom JSON loader, PT-BR prompt renderer. |
| `src/core/research/ProgramArchive.{h,cpp}` | Multi-island population database, MAP-Elites grid `(island, complexityBucket, tacticFamily)`, softmax elite sampling, SKEST cross-island sharing, failure memory (`recordFailure()` for `verify`, `metric`, `counterproof`, `worker_timeout`, `worker_failed`), weak-island reset, atomic `QSaveFile` JSON persistence. |
| `src/core/research/ProofEngine.{h,cpp}` | Deterministic seeded statistical comparison (`std::mt19937_64`): unpaired pooled permutation by default, explicit `paired=true`/`--paired` opt-in, returning `proven_improvement`, `no_significant_change`, `regression`, or `counterproof_falsified`. |
| `src/core/research/ResearchLoop.{h,cpp}` | Event-driven epoch/island loop wrapping `OrchestratorEngine` and asynchronous Stage-3 Counterproof (`goals::ProcessTask`), skipping redundant counterproof for candidates that do not improve the island's proven best, persisting `research-state.json`, `archive.json`, `research-journal.jsonl`, and watching `control/stop`. |
| `src/tools/zabotctl/ResearchCommands.{h,cpp}` | CLI subcommands: `papers`, `start`, `status`, `archive`, `stop`, `prove`. |

## CLI Usage

```bash
# List built-in DeepMind papers (filter by domain)
zabotctl research papers --domain math

# Start a scientific research loop with Stage-3 adversarial counterproof
zabotctl research start \
  --project /path/to/repo \
  --goal "Reduce exact 3x3 matmul bilinear rank from 27 to <= 23." \
  --domain math \
  --papers alphatensor,alphaevolve,alphaproof \
  --pool opencode-go/deepseek-v4.1-flash --pool opencode/deepseek-v4.1-flash-free \
  --metric-cmd "python3 bench/evaluate.py" \
  --metric-pattern "rank=([0-9]+)" \
  --direction minimize --target 23 \
  --verify-cmd "python3 -m unittest discover -s tests -q" \
  --counterproof-cmd "python3 bench/counterproof.py" \
  --protected bench/,tests/ \
  --islands 3 --waves-per-epoch 2 --max-waves 4 --auto-profile value

# Inspect state, archive, stop, or run formal A/B proof
zabotctl research status [<run_id>] [--json]
zabotctl research archive <run_id> [--json]
zabotctl research pause <run_id>
zabotctl research resume <run_id>
zabotctl research stop <run_id> [--reason TEXT]
zabotctl research prove --baseline 100,98,102 --candidate 40,42,38 --direction minimize \
  --baseline-counterproof 5/5 --candidate-counterproof 5/5 --json
```

## Scientific Evaluation Suite (`bench/research/`)

| Scenario | Domain | Papers | Metric (Baseline → Target) | Stage-3 Counterproof |
|---|---|---|---|---|
| `math-matmul-tensor` | `math` | `alphatensor,alphaevolve,alphaproof` | `rank` (`27 → ≤ 23`) | Exact 729-entry bilinear tensor + 100 CSPRNG products + AST check |
| `math-capset-funsearch` | `math` | `funsearch,alphaevolve,alphageometry2` | `score` (`112 → ≥ 136`) | Zero 3-APs + 3 random coordinate/sign symmetries + AST anti-table |
| `ai-optimizer-rsi` | `ai` | `alphaevolve,score,alphageometry2` | `loss` (`0.607603 → ≤ 0.05`) | Unseen CSPRNG-rotated ill-conditioned valleys + shifted Rosenbrock |
| `crypto-sbox-feistel` | `crypto` | `alphaproof,alphaevolve,score` | `score` (`-512 → ≥ 96`) | Full 256×256 LAT/DDT, SAC, anti-AES/inv-AES, AST anti-256-int table |
| `algo-sorting-network` | `algorithms` | `alphadev,alphaevolve,funsearch` | `comparators` (`590 → ≤ 180`) | Exhaustive Knuth 0-1 (`n=8,9,10,12`), 5,000 CSPRNG tests (`n=16`), unseen `n=11,13,14` |

### Frontier Multi-Epoch Suite (`bench/research/frontier-suite.json`)

| Scenario | Domain | Metric (Baseline → Target) | Purpose |
|---|---|---|---|
| `frontier-capset-150` | `math` | `score` (`112 → ≥ 150`) | Beyond 1-wave `136–143` zone (ceiling `177`) |
| `frontier-sorting-173` | `algorithms` | `comparators` (`590 → ≤ 173`) | 1 comparator from known optimum `172` |
| `frontier-sbox-trap` | `crypto` | `score` (`-512 → ≥ 104`) | Hidden Stage-3 trap: `opp_fixed == 0`, `min_deg == 7`, strict SAC `[0.47, 0.53]` |

See [`docs/benchmarks/2026-12-31-rsi-research-20-runs-report.md`](../benchmarks/2026-12-31-rsi-research-20-runs-report.md) (Rounds 1–2, 35 runs), [`docs/benchmarks/2026-12-31-rsi-research-v4-frontier-report.md`](../benchmarks/2026-12-31-rsi-research-v4-frontier-report.md) (Round 3 v4 + Frontier, 16 runs), [`docs/benchmarks/2026-12-31-rsi-research-round4-20-runs-report.md`](../benchmarks/2026-12-31-rsi-research-round4-20-runs-report.md) (Round 4 paired campaign + deterministic efficiency A/B, 20 runs), and [`docs/benchmarks/2026-12-31-rsi-research-v5-multi-model-proof-report.md`](../benchmarks/2026-12-31-rsi-research-v5-multi-model-proof-report.md) (v5 multi-model + persistent pool, 15 matched pairs / 30 runs; **101 runs total**).

## Recovery

New research runs persist an atomic `checkpoint.json` containing state, archive, configuration,
epoch activity, profile cooldowns and journal offsets. The legacy `research-state.json` and
`archive.json` files remain readable projections. A writer takes `research.lock` before recovery.
It checks the repository, configuration, ref and checkpoint before dispatch. Recovery resumes
the interrupted child run or uses the finished child snapshot to repeat an interrupted independent
check. Only committed epochs contribute to parent totals. An existing run ID cannot start a second
run. Older snapshots without the launch configuration remain readable through status and archive.
Explicit unsandboxed acceptance, when applicable, must be given again on resume.
See [long-running checkpoints](continuous-goals.md#long-running-checkpoints) for timing,
accounting and storage semantics.
