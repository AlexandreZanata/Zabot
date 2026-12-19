---
id: ADR-0006
title: JSON-RPC 2.0 IPC over a Unix socket
status: accepted
date: 2026-12-18
related: [ADR-0001, core-rpc]
supersedes: null
---

# ADR-0006 — JSON-RPC 2.0 IPC over a Unix socket

## Context
- The UI, the CLI and editors need to talk to `zabotd` with high-frequency streaming (token deltas), events resumable by `seq` and reverse requests (`browser_*` tools served by the UI).
- `AcpClient` already implements JSON-RPC 2.0 NDJSON framing.

## Decision
1. **Transport:** Unix socket at `$XDG_RUNTIME_DIR/zabot-orq/core.sock` (directory 0700), authenticated by `SO_PEERCRED` (same uid).
2. **Framing:** JSON-RPC 2.0, one message per line (NDJSON), UTF-8, 16 MiB maximum; framing code shared with ACP (`src/common/protocol/`).
3. **Protocol** specified in `docs/protocol/core-rpc.md`, with a JSON Schema. Semantic versioning in the `core/hello` handshake.
4. **D-Bus** only for desktop integrations (notifications, Secret Service, systemd, login1).
5. **Remote (F3):** socket forwarding over SSH (`ssh -L`), without opening TCP.

## Consequences
- **Benefits:** debuggable (`socat`, `jq`), same stack as ACP, clients outside Qt (CLI, editors, scripts).
- **Costs:** schema and versioning maintained by hand; no automatic stub generation at first.

## Alternatives considered
| Alternative | Why not |
|---|---|
| D-Bus | Poor for streaming, large payloads and schema evolution |
| Qt Remote Objects | Syncs `Q_PROPERTY` for free, but ties the protocol to Qt and has fragile versioning |
| gRPC | Heavy toolchain for local IPC; reconsider only for remote |
| HTTP + SSE over TCP (like OpenCode) | Requires network authentication; may come as a bridge in F3 |

## Verification
- AC-F2-03: the contract suite validates each message against `core-rpc.schema.json`.
