---
id: ADR-0018
title: Effort-aware scoring and escalation in the Auto model router
status: accepted
date: 2026-12-21
related: [ADR-0004, ADR-0005, ADR-0016, ADR-0017, INV-01, INV-11, INV-13, INV-14]
schema: docs/protocol/schemas/model-catalog.schema.json
---

# ADR-0018: Effort-aware scoring and escalation in the Auto model router

## Context

Modern native agent CLIs (such as `opencode acp`) expose a configurable reasoning `effort` option (`minimal`, `low`, `medium`, `high`, `xhigh`, `max`). Benchmark measurements from Artificial Analysis and coding leaderboards show that changing `effort` on the same model shifts quality significantly while multiplying reasoning/output tokens (cost) and task latency by 3x–10x+.

ADR-0017 ranked `(profile)` only. Without modeling `effort`, the router could over-spend quota by running routine edits at `max` effort or miscompare a model benchmarked at `max` against another benchmarked at `medium`.

## Decision

1. **Effort metadata in the model catalog:**
   - Extend `model-catalog.schema.json` with optional `default_effort` (the effort at which headline `benchmarks` and `speed` were measured) and optional `effort_overrides` (exact per-effort `benchmarks`, `output_tps`, `ttft_ms`, `quality_factor`, `cost_multiplier`, and `time_multiplier`).
   - Relative scaling defaults relative to `medium` (1.00): `minimal` (Q 0.78, cost 0.35, time 0.35), `low` (Q 0.87, cost 0.55, time 0.55), `medium` (1.00, 1.00, 1.00), `high` (Q 1.08, cost 1.85, time 1.80), `xhigh` (Q 1.14, cost 3.20, time 3.10), `max` (Q 1.18, cost 5.00, time 4.60).
   - Scores are normalized against each model's `default_effort` (`ratio = f(requested) / f(default)`), and exact `effort_overrides` take precedence whenever published.
2. **Joint `(profile, effort)` optimization:**
   - `ModelScoringEngine` evaluates `effort` on every candidate (using the profile's fixed `effort`, or optimizing over `auto.allowed_efforts` when `profile.effort` is empty or `"auto"` and `auto.consider_effort` is `true`, the default).
   - `OrchestratorEngine` applies `RoutingDecision::selectedEffort` onto `SessionConfig::profile.effort`, which `AcpClient` sends via `session/set_config_option`.
3. **Effort-first economic cascade:**
   - When `verify` fails and escalation runs, `selectEscalation()` may climb `effort` on the same free/low-cost profile (when strictly increasing `Q_eff`) before escalating to a costlier model.
4. **Telemetry expansion (INV-11):**
   - Add `telemetry` migration v3 (`ALTER TABLE te_model_outcomes ADD COLUMN last_effort TEXT NOT NULL DEFAULT ''`), preserving N-1 read compatibility.
   - Include `effort`, `cost_multiplier`, `time_multiplier`, and `quality_effort_factor` in `CandidateScore`, `RoutingDecision`, and `router.decision_recorded`.

## Consequences

- Routine tasks naturally run at lower effort (`minimal`/`low`/`medium`), preserving subscription quota (e.g. OpenCode Go) and lowering latency, while critical roles (`orchestrator`, `review`, `algorithm`) or escalated retries automatically allocate `high`/`xhigh`/`max`.
- Headline benchmarks measured at different effort levels (`max` vs `high` vs `medium`) are compared on a consistent baseline.
