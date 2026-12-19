---
id: plan-risks
title: Risks, pitfalls and rejected alternatives
status: current
updated: 2026-12-18
---

# Risks and alternatives

## Risks and pitfalls

| ID | Risk | Mitigation |
|---|---|---|
| R-01 | Collision with zabot 0.6.x: `zabot` package, `/opt/zabot`, `zabot.desktop`, APT source with unattended-upgrades, `~/.local/share/zabot` | Own identity (ADR-0002); INV-12; grep for hard-coded paths in CI |
| R-02 | `src/core/Bots.cpp` uses `/opt/zabot/node/bin/node` (the 0.6.x Node) | Path derived from the manifest prefix in F0 |
| R-03 | ACP permission is cooperative | Mandatory sandbox (ADR-0003, INV-08) |
| R-04 | `session/load` does not exist in every agent | Continuation prompt as a first-class path (`ResumeManager`) |
| R-05 | MCP-over-ACP is a protocol extension, not universal | `zabot-hub-bridge` fallback (ADR-0009) |
| R-06 | Ubuntu 24.04+ restricts unprivileged user namespaces | AppArmor profile in the deb/RPM; AppImage falls back to Landlock only |
| R-07 | The agents' own sandboxes fail when nested (Claude Code uses bubblewrap; Codex uses Landlock/seccomp) | Turn off the agent's sandbox when Zabot's is active, or allow nested userns; test matrix |
| R-08 | The common `.git` must be writable in the sandbox (objects and refs) | `config` and `hooks` remounted read-only; refs outside `refs/heads/zabot/*` and `refs/zabot/*` rejected |
| R-09 | Worktrees: same branch in two worktrees, submodules/LFS, disk, IDE indexing | Branch per task; shared caches; reflink; `git worktree prune`; cleanup TTL |
| R-10 | The warm pool consumes memory (one Node CLI per warm session) | `max_warm`, idle TTL, PSI-based eviction, no warming of accounts without quota |
| R-11 | Parallelism multiplies cost and hits per-account rate limits | Per-account slots, quota filter in the router, per-run/per-task budgets |
| R-12 | SQLite on an NFS home | `locking_mode=EXCLUSIVE` (single writer) or database on a local disk |
| R-13 | QtSql gives no control over FTS5 and backup | Own SQLite via the C API (ADR-0007) |
| R-14 | Context properties are invisible to `qmllint`; breakages only show at runtime | QML surface audit in CI; registration as a singleton only if equivalence is proven |
| R-15 | Wayland: the clipboard requires focus; window activation | Clipboard only in the UI; xdg-activation |
| R-16 | UI and daemon on different versions after a partial update | `core/hello` handshake + `UpdateRequiredOverlay` |
| R-17 | WebEngine is heavy and lives in the UI | With no UI open, the `browser_*` tools answer "indisponível" (unavailable); headless worker evaluated after F2 |
| R-18 | Tools that ignore `HTTPS_PROXY` break in `restricted` mode | They fail closed (safe); document exceptions per policy |
| R-19 | Latency targets measured only with the fake agent hide the real vendor cost | Continuous measurement in production (`te_handoffs`) and nightly tests with real agents |

## Rejected alternatives

| Alternative | What would be gained | Why it was rejected |
|---|---|---|
| Permanent monolith | Simplicity | Loses resuming without the UI, headless operation, updating without killing turns, secret isolation |
| Web UI (Tauri/Electron, like the OpenCode desktop) | Free web client | Violates the requirement to keep the QML look |
| `opencode serve` as the core | Ready-made sessions and tools | Ties us to one harness, brings Node into the core, loses multi-vendor; OpenCode joins as an ACP agent |
| Own LLM loop | Fine-grained control of context | Contradicts the native agent directive (ADR-0004); loses harnesses and subscriptions |
| Agent spawn per message | Simplicity | Seconds per handoff; contradicts ADR-0005 |
| D-Bus as the main IPC | Native integration | Poor for streaming and schemas; kept only for the desktop |
| Qt Remote Objects | Automatic property synchronization | Ties the protocol to Qt and has fragile versioning |
| Local gRPC | Generated stubs | Heavy toolchain for local IPC |
| Full event sourcing with replay | Complete state reconstruction | High cost; outbox + projections is enough |
| Container per task as the default | Isolation and reproducible toolchain | Slow, integrates poorly with local toolchains; optional in F3 |
| Flatpak | Broad distribution | Needs host tools and to create its own sandbox |
| Sharing the 0.6.x `zabot.db` | Same conversations in both apps | Concurrent writes and cross migrations |
