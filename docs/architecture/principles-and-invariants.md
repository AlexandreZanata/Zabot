---
id: arch-principles
title: Principles and invariants
status: current
updated: 2026-12-22
related: [ADR-0001, ADR-0003, ADR-0004, ADR-0005, ADR-0007, ADR-0009]
---

# Principles and invariants

**Principles** guide choices. **Invariants** are verifiable rules: a PR that violates an invariant needs an ADR that supersedes it, approved **before** the code.

## Principles

| ID | Principle | Why |
|---|---|---|
| P-01 | **Native agents, always.** Zabot orchestrates native CLIs via ACP and has no LLM loop of its own. | Native harnesses evolve faster than any loop of ours and use the dev's own accounts and subscriptions. |
| P-02 | **Coordination at memory speed.** Warm sessions, push delivery, compact handoffs: the only time left is the model's. | Multi-agent orchestration only pays off if coordination is nearly free. |
| P-03 | **Rotation is policy, not chance.** Who takes each task and each turn comes from a router that weighs affinity, quota, latency and diversity. | Quotas and limits are per account; cross-vendor review catches more errors. |
| P-04 | **The core does not depend on the window.** | Tasks last hours; WebEngine, GPU and QML are the most unstable part. |
| P-05 | **QML contracts are a frozen public API.** | The 140 QML files are the product's look and feel. |
| P-06 | **The sandbox is the boundary; ACP permission is the experience.** | `session/request_permission` depends on the agent cooperating. |
| P-07 | **All state is a durable event, in the same transaction as the projection.** | Resumption, audit and multi-client through the same mechanism. |
| P-08 | **One task = one worktree + one identity + one budget.** | Isolation of files, credentials and cost by construction. |
| P-09 | **Linux-native, with graceful degradation.** | systemd, D-Bus, Secret Service and cgroups when available; fallback when not. |
| P-10 | **AI-first: documentation is a contract.** | AI agents build this product; precise docs and machine-readable catalogs prevent regressions. |
| P-11 | **Evolution without a big bang.** | Each phase delivers a usable product; the UI↔core boundary exists before it becomes a process boundary. |

## Invariants

| ID | Rule | How to verify |
|---|---|---|
| INV-01 | Agent work (executing, planning, reviewing, summarizing, compacting) only runs on **native agents via ACP**, from the catalog in `src/core/Bots.cpp`. Calling inference APIs (Anthropic, OpenAI, Google…) from Zabot is forbidden. Usage and quota queries (`Usage`) do not count as agent work. | CI greps `src/` for inference endpoints and LLM SDKs; ADR review. |
| INV-02 | The **140 files** in `ui/qml/` do not change, except at extension points **EXT-1** (`Main.qml`) and **EXT-2** (`ToolsPanel.qml`), with an ADR and before/after screenshots. New screens are new files in `ui/qml/features/tasks/` or `ui/qml/features/dev/` (ADR-0022). | CI blocks diffs in `ui/qml/**` without the `qml-justified` label; screenshot tests. |
| INV-03 | The surface of the **28 context objects** (properties, methods, signals, return types) and the model roles used by QML are preserved. `Dev` (ADR-0022) is an addition. | Surface audit test (QML × `QMetaObject`), from F0 on. |
| INV-04 | The UI thread never blocks: no nested `QEventLoop`, `waitFor*`, `sleep`, or synchronous disk or network IO. | Event-loop heartbeat in debug builds (SLO-07); CI grep for the forbidden patterns in `src/ui/`. |
| INV-05 | Only the core's `StoreWriter` writes to SQLite. UI, sidecars and agents never open the database. | Grep for `sqlite3_open`/`QSqlDatabase` outside `src/core/store/`. |
| INV-06 | The event (`ev_events`) and the projections are written **in the same transaction**; the push to clients happens only after the commit. | Persistence tests with a failure injected between steps. |
| INV-07 | Every task runs in the workspace that its **mode** allows (own worktree, reusable temporary copy, or the project folder under a write lease), inside `zabot-sandbox`, as a **principal** with a scoped token. **Two writers never share a folder.** The user's checkout is written only under an explicit policy rule (ADR-0023). | Integration tests: the agent tries to write outside its folder and is denied; a second writer waits or gets a copy (`dev_sessions`). |
| INV-08 | No security guarantee depends solely on `session/request_permission`. | ADR review; sandbox tests with the agent in "approve everything" mode. |
| INV-09 | Secrets are never stored in plain text on disk or in the worktree. They are injected just in time (env or MCP header) and redacted in logs, transcripts and events. | Redaction test; secret scanning in CI. |
| INV-10 | The agent↔agent path has no polling or `sleep`, and does not spawn when a warm agent is available. Every wait is event-driven (SLO-01 to SLO-04). | Latency tests with the fake ACP agent; grep for polling `QTimer` in `core/bus` and `core/pool`. |
| INV-11 | The schema only changes through **per-module migrations** (`ev_migrations`), in expand/contract style, with a backup first. Version N-1 of the app can still read the database. | Test that opens the migrated database with the N-1 binary. |
| INV-12 | The zabot 0.6.x data directory (`~/.local/share/zabot`) is **read-only** for the new product; the import uses `mode=ro`. | Importer test with the legacy directory mounted read-only. |
| INV-13 | User-facing messages in the app, CLI, daemon, and engine support PT-BR and EN runtime i18n (default PT-BR; ADR-0016 amends ADR-0011). Documentation, code identifiers, code comments, commit messages, events and tables stay in English. | Review, unit tests for PT/EN catalog parity, plus a docs-language lint [planned: F0]. |
| INV-14 | Docs and catalogs (`docs/ai/*.yaml`, `docs/protocol/schemas/*.json`) change in the **same PR** as the behavior. | PR checklist; `tools/check_docs.py` in CI (`goals` workflow) checks the schemas, the example spec, the catalogs and the links. |
| INV-15 | Tests use a temporary `ZABOT_DATA_DIR`. No secrets, phone numbers, QR codes or personal data in fixtures, logs or docs. | Scanning in CI; review. |

## When an invariant gets in the way

1. Do not work around it. Write an ADR (`docs/adr/0000-template.md`) with context, alternative and cost.
2. If approved, update this table, `manifest.yaml` and `AGENTS.md` in the same PR.
