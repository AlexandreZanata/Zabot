---
id: ADR-0017
title: Benchmark-driven Auto model router and economic cascade
status: accepted
date: 2026-12-20
related: [ADR-0004, ADR-0005, ADR-0015, ADR-0016, INV-01, INV-05, INV-11, INV-13, INV-14]
schema: docs/protocol/schemas/model-catalog.schema.json
---

# ADR-0017: Benchmark-driven Auto model router and economic cascade

## Context

Developers running Zabot across multiple native agent CLIs (OpenCode, Claude Code, Codex, Gemini CLI, Qwen) frequently combine free tiers, low-cost fixed subscriptions (e.g. OpenCode Go, Claude Pro), and optional pay-per-token profiles. Static per-role lists (`rotate`, `least_loaded`, `failover`) cannot account for:

1. Role-specific capability differences (a model strong at algorithmic coding may lag on multi-file repo editing or multi-turn tool calling).
2. True effective cost under fixed subscriptions (remaining quota window headroom and output verbosity matter more than headline `$/1M tokens`).
3. Empirical performance on the user's actual repository and toolchain (public benchmark scores reflect a benchmark scaffold, not the user's stack).

At the same time, **INV-01** forbids calling any LLM API to plan or route tasks.

## Decision

1. **Deterministic benchmark-driven scoring (`Strategy::Auto`):**
   - Introduce `ModelCatalog` and `ModelScoringEngine` inside `src/core/router/` (`zabotorch`, pure `Qt6::Core`, zero LLM calls).
   - Maintain a modular JSON catalog validated by [`model-catalog.schema.json`](../protocol/schemas/model-catalog.schema.json) with explicit `source_kind` (`bundled_prior`, `artificial_analysis_api`, `external_snapshot`, `local_override`) and required public `attributions` (e.g. Artificial Analysis).
   - Support live ingestion via `zabotctl catalog sync` from Artificial Analysis Data API v2 (`https://artificialanalysis.ai/api/v2/language/models`, `x-api-key` read from env/vault, never hardcoded) plus merging external benchmark JSON snapshots (`swe_bench_verified`, `swe_bench_pro`, `live_code_bench`, `terminal_bench`, `aider_polyglot`, `bfcl`, etc.).
2. **Per-role competency vectors + Bayesian local calibration:**
   - Map each orchestrator role (`orchestrator`, `plan`, `implement`, `algorithm`, `terminal`, `test`, `review`, `repair`, `research`, `integrate`) to role-specific benchmark weights.
   - Blend public prior with local empirical outcomes stored in SQLite (`te_model_outcomes`, `telemetry` migration v2, expand-only for N-1 compatibility per **INV-11**):
     `Q_eff = (1 - alpha) * Q_prior + alpha * Q_local`, with `alpha = n / (n + 10)`.
3. **Subscription-aware effective cost and Auto profiles:**
   - Model `free` (`base_cost = 0`), `subscription` (monthly weight / estimated turns per window, scaled by `1 / (quota_headroom + 0.05)` for automatic backpressure as a 5h/weekly window drains), and `payg` (input/output pricing multiplied by verbosity factor).
   - Provide six deterministic profiles using log-linear scoring (numerically safe when `cost = 0`): `free_first`, `value`, `balanced`, `performance`, `fastest`, and `budget_guard`.
   - Enforce a strict `allow_models` allowlist before ranking (compatible with `PolicyEngine`).
4. **Economic cascade (`Free/Cheap -> Verify -> Escalate`) and auditable receipts:**
   - When `auto.cascade` is enabled (default `true` for `free_first` and `value`, configurable otherwise) and `verify` fails, `OrchestratorEngine` escalates to the next strictly stronger eligible model in the allowlist rather than retrying the same cheap/free model blindly.
   - Emit `router.decision_recorded` (including prior/local breakdown, effective cost, attribution, and estimated savings % vs. the costliest eligible model) and `router.escalated`.
5. **User-facing messages:** localize CLI, recommendation reasons, and errors in PT-BR (default) and EN (**INV-13** as amended by **ADR-0016**).

## Consequences

- **Positive:** Developers on cheap subscriptions and free tiers maximize savings while preserving verified quality and provider diversity on reviews. Every routing decision is reproducible and auditable without spending LLM tokens.
- **Caveat:** Bundled offline catalog values are explicitly tagged `bundled_prior` (never presented as live API readings). Users should run `zabotctl catalog sync` with their own Artificial Analysis key and/or verified benchmark snapshots for up-to-date numbers, and keep Artificial Analysis attribution wherever displayed.
