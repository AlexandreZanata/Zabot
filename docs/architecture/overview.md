---
id: arch-overview
title: Target architecture overview
status: current
updated: 2026-12-18
related: [ADR-0001, ADR-0004, ADR-0005, ADR-0006, ADR-0009]
---

# Overview

Zabot moves from a monolithic app to **one core per user (`zabotd`) and thin clients**. The core coordinates **native agents via ACP**, each task in its own worktree and its own sandbox. The Qt/QML UI (the original 140 QML files) becomes a client that reads from a local cache and talks to the core over JSON-RPC on a Unix socket.

**Reference:** OpenCode's new client, which separates a headless server from thin clients subscribed to an event stream, uses session trees for subagents, allow/ask/deny permissions by default and per-turn git snapshots. **Differences:** our core does not run an LLM loop (INV-01): it orchestrates agents from several vendors. And the client is native QML, not web.

## Processes and channels

```mermaid
flowchart TB
  subgraph GUI["Graphical session (Wayland/X11)"]
    UI["zabot — Qt Quick UI<br/>140 QML · proxy ViewModels · ClientStore"]
    WE["QtWebEngineProcess<br/>browser/PDF"]
  end
  subgraph EXT["External clients"]
    CTL["zabotctl (CLI)"]
    ED["Editors via ACP<br/>(zabotctl acp)"]
  end
  subgraph SVC["systemd --user · zabot.slice"]
    subgraph D["zabotd"]
      ORQ["Orchestrator<br/>Scheduler · ResumeManager"]
      RT["AgentRouter<br/>rotation"]
      POOL["AgentPool<br/>warm sessions"]
      BUS["AgentBus<br/>agent↔agent push"]
      HUB["HubServer<br/>MCP gateway"]
      POL["PolicyEngine"]
      ST["StoreWriter<br/>EventLog"]
    end
    subgraph T1["per-task systemd scope (zabot-tasks.slice)"]
      SB["zabot-sandbox<br/>bwrap + Landlock + seccomp"]
      AG["native ACP agent<br/>Claude Code · Codex · Gemini · OpenCode…"]
    end
    HB["zabot-hub-bridge<br/>(MCP stdio fallback)"]
    PX["egress proxy<br/>allowlist"]
    SC["Go sidecars<br/>WhatsApp · Telegram · Discord"]
  end
  DB[("zabot.db<br/>SQLite WAL")]
  BL[("blobs/ sha256")]
  WT[("git worktrees")]
  OS["D-Bus: Notifications · Secret Service<br/>systemd1 · login1 · portals"]
  NET["Vendor APIs · remote MCP · GitHub/GitLab"]

  UI <-->|"JSON-RPC 2.0 / UDS core.sock"| D
  CTL <-->|"JSON-RPC / UDS"| D
  ED <-->|"ACP stdio"| CTL
  UI --- WE
  POOL -->|"StartTransientUnit"| SB --> AG
  POOL <-->|"ACP stdio + MCP-over-ACP"| AG
  AG -.->|"MCP stdio (fallback)"| HB -.->|"UDS hub.sock + token"| HUB
  AG -->|"HTTPS"| PX --> NET
  D <-->|"line-delimited JSON"| SC
  ST --> DB
  ST --> BL
  ORQ -->|"git worktree/checkpoint/merge"| WT
  AG -->|"rw only in its own worktree"| WT
  D <--> OS
  UI <--> OS
  HUB -.->|"browser_* requests to the provider UI"| UI
```

## Who talks to whom

| From → To | Protocol | Notes |
|---|---|---|
| UI, `zabotctl` ↔ `zabotd` | JSON-RPC 2.0 NDJSON over `$XDG_RUNTIME_DIR/zabot-orq/core.sock` ([core-rpc](../protocol/core-rpc.md)) | `SO_PEERCRED` (same uid), `core/hello` handshake, events with `seq` |
| `zabotd` ↔ agent | ACP v1 over stdio | Current `AcpClient`, plus mediated `terminal/*` and `fs/*` |
| Agent → hub tools | MCP-over-ACP (preferred) or `zabot-hub-bridge` → `hub.sock` | Token and scope per principal (`id_principals`) |
| `zabotd` → MCP connectors | HTTP/stdio, persistent connections | MCP gateway (ADR-0009): the agent only sees the `hub` server |
| `zabotd` ↔ sidecars | Line-delimited JSON `{id, op, args}` | Current protocol, unchanged |
| `zabotd` → OS | D-Bus | `systemd1` (scopes), `login1` (inhibit suspend), `Notifications`, Secret Service |
| UI → OS | D-Bus/portals | FileChooser, OpenURI, clipboard (UI only) |
| `zabotd` → UI | Reverse request on the same socket | `browser_*` tools; the UI registers as the `browser` provider |
| Large data | `sha256` reference | The UI reads `blobs/` directly (same uid); no large payloads on the socket |

## From the monolith to zabotd (ADR-0001)

| Step | Phase | What changes |
|---|---|---|
| 1 | F0 | `libzabotcore` without QtGui; asynchronous `CoreApi` interface (commands + events); ViewModels talk only to `CoreApi` + `ClientStore`; `InProcessCore` implementation |
| 2 | F1 | Orchestrator, pool, bus, router, policies and sandbox are born **behind** `CoreApi` |
| 3 | F2 | `zabotd` = `libzabotcore` + `RpcServer`; the UI uses `RemoteCore`; `ZABOT_INPROC=1` keeps the in-process mode for tests; `flock` on `core.lock` ensures one core per user |

**Stays in the UI:** `App`, `Ui`, `Avatars`, `Markdown`, `Actions`, `Attention` (derived), `Browsers` (WebEngine) and the clipboard. Everything else becomes a proxy (see [UI and QML contracts](ui-and-qml-contracts.md)).

## Read next

- [Native agents and rotation](native-agents-and-rotation.md): how agent-to-agent interaction stays in the millisecond range.
- [Orchestrator](orchestrator.md): runs, tasks, worktrees and integration.
- [Security](security.md) and [Persistence](persistence.md).
