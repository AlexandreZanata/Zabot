---
id: ADR-0020
title: Full enterprise hardening, telemetry v4 effort decay, signed catalogs, SCM, SSH daemon tunnel, and UI extension readiness
status: accepted
date: 2026-12-21
---

# ADR-0020: Full Enterprise Hardening, Telemetry v4, Signed Catalogs, SCM, SSH Tunnel, and UI Extension Readiness

## Context

After `ADR-0016` (security/store/daemon/i18n) and `ADR-0017`–`ADR-0019` (Auto router, effort scoring, benchmark harmonization), several gaps remained between standalone tested components and end-to-end production behavior:

1. `Sandbox.cpp` only chained `zabot-sandbox`, `NetProxy`, and `systemd-run --user --scope` when callers set explicit paths/flags, and did not enforce `--unshare-net` when an allowlist required fail-closed network isolation without a userspace netns relay (`slirp4netns`/`pasta`).
2. `AgentPool` lacked automatic cold-start retry on transient `init timeout` failures observed during live OpenCode Go testing (`opencode-go/claude-haiku-5-5`).
3. `HubServer` enforced principal scopes, but did not expose policy/pinning/approval hooks on every `tools/call` across ACP, HTTP, and Unix bridge transports.
4. `OrchestratorEngine` and `GoalEngine` persisted `journal.jsonl` without streaming `ev_events` and `te_model_effort_outcomes` directly into `StoreWriter`.
5. `te_model_outcomes` aggregated by `(profile_id, role)` with only `last_effort` and no exponential time decay.
6. Model catalogs lacked TTL checks, missing-model alerts, normalized external benchmark connector parsers, and cryptographic signature verification (Ed25519).
7. Planned enterprise modules (`src/core/scm/`, SSH remote tunnel for `zabotd`, `.deb`/AppArmor packaging, multi-day soak harness, and headless UI proxy models for `EXT-1`/`EXT-2`) were not yet implemented.

## Decision

1. **Default kernel sandbox chaining & honest `netns` fallback (`zabotgoals` / `zabotorch`):**
   - `SandboxPolicy::useZabotSandbox` defaults to `true`: when `policy.enabled` and `zabot-sandbox` is discovered (sibling binary directory or `PATH`), `sandbox::wrap()` chains `bwrap` → `zabot-sandbox`.
   - `SandboxPolicy::useSystemdScope` enables optional `systemd-run --user --scope` cgroup v2 resource limits when a working user manager is detected, with safe fallback when unavailable.
   - When `policy.network == false` or `policy.failClosedNetwork == true` without a userspace netns relay (`slirp4netns`/`pasta`), `bwrap --unshare-net` is enforced so processes cannot bypass `HTTP_PROXY`/`HTTPS_PROXY`. When `proxyUrl` is set and network is enabled, `HTTP_PROXY`/`HTTPS_PROXY`/`ALL_PROXY` are forwarded cleanly.
2. **Cold-start retry in `AgentPool`:**
   - Add event-driven retry (`m_initRetryCount = 1`, `m_initRetryBackoffMs = 500` via `QTimer::singleShot`, zero polling/blocking) when a cold session fails before emitting text/tool output with a transient init failure or exit prior to `sessionReady`.
3. **`HubServer` policy, pinning, and approval hooks + direct `StoreWriter` sinks:**
   - Keep `zabotorch` `Qt6::Core`-only by exposing `setPolicyHook`, `setToolPinHook`, and `setApprovalHook` on `HubServer`, invoked for every `tools/call` across all three transports (ACP, HTTP, Unix socket).
   - Expose `setEventSink` and `setOutcomeSink` on `OrchestratorEngine` and `GoalEngine`, wired automatically by `zabotctl run`/`goal` and `InProcessCore` to persist directly into SQLite via `StoreWriter` (while preserving `journal.jsonl` for backward compatibility).
4. **Telemetry v4 `(profile_id, role, effort)` with exponential time decay (`INV-11`):**
   - Add expand-only migration `telemetry` v4 creating `te_model_effort_outcomes` (`PRIMARY KEY (profile_id, role, effort)`), leaving `te_model_outcomes` intact for N-1 compatibility.
   - `ModelTelemetryStore::loadEffortOutcomes(db, halfLifeDays = 30.0)` weights outcomes with `0.5^(ageDays / halfLifeDays)`. `ModelScoringEngine` prefers effort-keyed statistics and falls back to `(profile_id, role)`.
5. **Quota feed, benchmark connectors, missing-model alerts, TTL cache, and Ed25519 signed catalogs:**
   - Add pure-`QtCore` `QuotaFeed` (5h/weekly window snapshots → `AgentRouter::setQuotaHeadroom`) and `CatalogSync` (TTL check, missing-model diff, connectors for SWE-bench, LiveCodeBench, Terminal-Bench, Aider Polyglot, BFCL).
   - Add `CatalogSignature` in `zabotcore` using OpenSSL 3.0 `EVP_PKEY_ED25519` (`zabotctl catalog sign|verify`, opt-in `--require-signed`).
6. **SCM, SSH remote transport, packaging, soak harness, and `INV-02` compliance:**
   - Add `src/core/scm/ScmProvider` (async `gh` CLI wrapper, `PolicyEngine`-gated `pr.merge`/`git.push`).
   - Add `src/client/SshTunnel` (non-blocking `ssh -L` Unix-socket tunnel for `RemoteCore` / `zabotctl daemon --ssh`).
   - Add `packaging/apparmor/zabot-orq`, `packaging/deb/build_deb.sh` (testable with `dpkg-deb`), `packaging/rpm/zabot-orq.spec`, `packaging/systemd/install-user-units.sh`.
   - Add `tests/soak/run_soak.py` supporting 24h–72h continuous runs (RSS, WAL size, FD count, log rotation).
   - Add headless `CoreApi`-backed proxy models (`TasksProxy`, `ChangesProxy`, `AutoRouterProxy`) and `docs/plan/ui-ext1-ext2-spec.md`. Do **not** modify any of the 140 frozen files under `ui/qml/` in headless environments lacking `Qt6Qml`/`Qt6WebEngineQuick`, because `INV-02` strictly requires real before/after screenshots.

## Consequences

- Security mediation, kernel sandboxing, and SQLite telemetry work automatically out of the box without manual post-run commands.
- `zabotgoals` and `zabotorch` remain strictly `Qt6::Core`-only; `libcrypto` is linked optionally only into `zabotcore`.
- Environment limitations (missing `Qt6Qml`/`WebEngineQuick`, unauthenticated `claude` OAuth, missing `libvterm`, `rpmbuild`, `glab`, `slirp4netns`/`pasta`, and wall-clock 72h soak) are documented transparently instead of stubbed as complete.
