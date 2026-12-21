---
id: ADR-0019
title: Cross-benchmark scale harmonization, source trust weights, and automatic effort discovery
status: accepted
date: 2026-12-21
related: [ADR-0017, ADR-0018, INV-01, INV-05, INV-11, INV-13, INV-14]
schema: docs/protocol/schemas/model-catalog.schema.json
---

# ADR-0019: Cross-benchmark scale harmonization, source trust weights, and automatic effort discovery

## Context

Live evaluation on 2026-12-21 (`docs/benchmarks/2026-12-21-auto-router-live-eval.md`) revealed three concrete issues:

1. **Incommensurable raw scales:** Artificial Analysis Intelligence Index v5.1 currently spans roughly `0.13–0.60` (Gemini Helium `xhigh` = `0.55`, Claude Sonnet 5.5 `max` = `0.54`), whereas `SWE-bench Verified` spans `0.35–0.92` and `LongBench V2` reaches `0.68`. Comparing raw `0–1` numbers let vendor-reported `flint-v1.1-free` (`0.742`) and `subq-savant-1.4-free` (`0.68`) outrank `claude-sonnet-5.5` (`0.54`) and `gemini-helium` (`0.55`).
2. **Unweighted vendor self-reports:** Vendor-reported scores carry optimistic scaffold/selection bias compared to independent harnesses and live APIs.
3. **Per-model effort capability mismatch:** Probing `opencode acp` after `session/set_config_option(model)` showed each model exposes a distinct `effort` list (e.g. `deepseek-v4.1-flash`: `low/high/max/default`; `hy4-flash-free`: `none/high/default`; `flint-v1.1-free`, `iceman-free`, `mimo-v2.6-flash-free`, `big-pickle`: none). `AcpClient` also queued `effort` from the initial model's `configOptions` rather than re-reading the newly selected model's response.

## Decision

1. **Per-benchmark linear frontier harmonization (`benchmark_scales`):**
   - Map each raw benchmark score from its `[floor, frontier]` range onto a unified `[0.10, 0.98]` capability index (clamped to `[0.05, 1.00]`).
   - Built-in defaults match the current leaderboard ranges and can be overridden in `model-catalog.json` via top-level `benchmark_scales`.
2. **Source trust shrinkage (`trust_weight` & `vendor_report`):**
   - Allow `kind: "vendor_report"` and explicit `trust_weight` (`0.0–1.0`) on catalog sources.
   - Default weights: `artificial_analysis_api` (`1.00`), `local_override` (`1.00`), `external_snapshot` (`0.95`), `bundled_prior` (`0.80`), `vendor_report` (`0.72`).
   - Shrink harmonized priors toward neutral `0.50`: `Q_trusted = trust * Q_harmonized + (1 - trust) * 0.50`.
   - Expose `raw_prior` and `trust_weight` alongside `q_prior`/`q_local`/`q_eff` in every routing receipt.
3. **Accurate per-model effort discovery and runtime re-sync:**
   - Allow `"none"` and `"default"` in `supported_efforts`/`default_effort`. Models with `supported_efforts: ["default"]` are evaluated as a single non-configurable candidate (no phantom effort grid).
   - `AcpClient::applyNextConfig()` re-inspects `configOptions` returned by `session/set_config_option("model")` so `m_requestedEffort` is applied only when supported by the *selected* model.
   - Add `zabotctl catalog probe-efforts` to discover real `supported_efforts` via ACP inside `bwrap`.
4. **Operational tooling & hygiene:**
   - Add `zabotctl auto calibrate <journal.jsonl>` (imports `router.decision_recorded` and task outcomes into SQLite via `StoreWriter`, respecting **INV-05**) and `zabotctl auto savings` (summarizes average savings and per-model calibrated reliability).
   - Exclude Python bytecode caches (`__pycache__/`, `*.pyc`, `*.pyo`) from `WorktreeManager::commitAll()`.

## Consequences

- Independent frontier models (`gemini-helium@xhigh`, `claude-sonnet-5.5@max`) consistently rank above mid-tier and vendor-reported free models under `performance`, while free/Go models still dominate `free_first` and `value` via effective-cost and quota-headroom weighting.
- Zero `-32602 effort not found` errors during live runs, and clean git diffs without stray `.pyc` artifacts.
