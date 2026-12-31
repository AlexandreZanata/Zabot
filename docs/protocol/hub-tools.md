---
id: hub-tools
title: Hub tools (MCP) exposed to agents
status: current
updated: 2026-12-22
related: [ADR-0005, ADR-0009, ADR-0021, ADR-0024, ADR-0025, arch-native-agents, arch-orchestrator]
schema: docs/protocol/schemas/hub-tools.schema.json
---

# Hub tools

The `hub` is the **only** MCP server a native agent receives (ADR-0009). It arrives via MCP-over-ACP (`type: "acp"`, already implemented in `AcpClient::setAcpMcpTools`) or, as a fallback, via `zabot-hub-bridge` (stdio → `hub.sock` with the principal's token).

- **Source of the definitions:**
  - existing tools: in code (`hubToolSchemas()` in `src/core/Chat.cpp:297`, `roomToolSchemas()` in `src/core/Features.cpp:3515`, `channelToolSchemas()` in `src/core/Features.cpp:6541`);
  - new tools: the `inputSchema`s in [`schemas/hub-tools.schema.json`](schemas/hub-tools.schema.json).
- **Migration:** in F0 the existing ones move into the same JSON, which becomes the single source loaded by `HubServer`.

## 1. Catalog

| Tool | What it does | Scopes | State |
|---|---|---|---|
| `ask_user` | Question card to the owner; the choice comes back as a message | all | exists |
| `propose_routine` | Proposes a routine (`zabot:routine:` card) | `chat` | exists |
| `request_app` | Asks for an app connection (`connect_app`/`approve_app`) | `chat` | exists |
| `attach_file` | Attaches a file to the reply (blob + `ev_blobs`) | all | exists |
| `list_teammates` | Lists available teammates | `chat`, `channel` | exists |
| `message_agent` | Request to another agent; the reply arrives as a new message | `chat`, `channel`, task | exists; F1 adds optional `kind`, `refs`, `priority` |
| `find_tools` / `call_tool` | Discovery and calls on the connectors (MCP gateway). `call_tool` passes the connector gate and may wait for the owner ([security, 3.1](../architecture/security.md#31-connector-gate-adr-0021)) | `chat`, `connectors` | exists; F1 adds a pinned hash and policy |
| `whatsapp_read` / `whatsapp_act` | Reading and actions on WhatsApp through the sidecar | `chat`, `channel` | exists |
| `browser_navigate`, `browser_snapshot`, `browser_act`, `browser_evaluate` | Internal browser (served by the provider UI) | `chat` | exists |
| `room_handoff`, `mail_send`, `mail_reply`, `mail_inbox`, `file_share`, `file_list`, `file_fetch` | Room tools | `room` | exists |
| `task_create` | Creates a subtask in the DAG (the router picks the agent if omitted) | `orchestrator`, `implement` | exists (ADR-0015, `zabotorch`) |
| `task_status` | State of one or more tasks, without waiting | `orchestrator`, `implement` | exists (ADR-0015, `zabotorch`) |
| `task_wait` | Event-driven wait (≤ 300 s per call, repeatable) | `orchestrator`, `implement` | exists (ADR-0015, `zabotorch`) |
| `task_result` | Summary, branch, diffstat, verification, artifacts | `orchestrator`, `implement`, `review` | exists (ADR-0015, `zabotorch`) |
| `task_cancel` | Cancels, cascading by default | `orchestrator` | exists (ADR-0015, `zabotorch`) |
| `handoff` | Passes the turn with a compact handoff (see `native-agents-and-rotation.md` §6) | `room`, `orchestrator`, `implement`, `review` | exists (ADR-0015, `zabotorch`) |
| `board_read` / `board_write` | Run board (`me_board`), with CAS via `expected_version` | all in the run | exists (ADR-0015, `zabotorch`) |
| `artifact_put` / `artifact_get` | Artifacts by reference (`me_artifacts`, `ev_blobs`) | all in the run | exists (ADR-0015, `zabotorch`) |
| `goal_status` / `goal_stop` | State (with alerts) of a continuous goal run and a stop request from the chat or orchestrator, equivalent to `zabotctl goal status/stop` (ADR-0010, ADR-0015) | `chat`, `orchestrator` | exists (`Chat.cpp` + `HubServer`) |
| `agents_available` | Rotation candidates for a role: warm/cold, quota headroom, average latency | `orchestrator` | exists (ADR-0015, `zabotorch`) |
| `memory_search` / `memory_read` / `memory_note` | Project memory (ADR-0024), always limited to the session's project. The text comes marked as history, not as instruction | `memory` | exists (dev mode) |
| `github_find` / `github_call` | GitHub MCP server through the core (ADR-0025): find a tool, call it in the project's repository. Reads are free, writes wait for the owner | `github` | exists (dev mode) |
| `gh_command` | The session's `gh`. The core classifies the command, runs it with its own token and returns the output | `github` | exists (dev mode) |
| `deliver` | Asks to deliver the session's work. The owner confirms; the delivery runs when the turn ends | `deliver` | exists (dev mode) |

## 2. Scopes by role

The principal's token (`id_principals.permissions_json`) defines the set of tools that `tools/list` returns. `zabot-hub-bridge` receives the token via `ACP_HUB_TOKEN`; in MCP-over-ACP the scope comes from the session itself.

| Role | Tools |
|---|---|
| `orchestrator` | `task_*`, `board_*`, `artifact_get`, `agents_available`, `message_agent`, `ask_user` |
| `implement` | `task_create` (only `depth < 3`), `task_status`, `task_wait`, `task_result`, `board_*`, `artifact_*`, `handoff`, `message_agent`, `ask_user`, `attach_file`, `find_tools`, `call_tool` |
| `review` | `task_result`, `board_*`, `artifact_*`, `message_agent`, `handoff` (read-only in the worktree) |
| `room` | Room tools + `handoff`, `board_*` |
| `channel` | `whatsapp_*`, `message_agent`, `list_teammates` (as today) |
| `connectors` | `find_tools`, `call_tool`. For chat agents without MCP-over-ACP, over HTTP or the stdio bridge |
| `memory`, `github`, `deliver` | Added by a dev mode session: `memory` to every role, `github` when the project has a repository, `deliver` only to the commander of a session that may write |
| `chat` | The chat's current set + `task_create` if the bot has the orchestrator role |

## 3. Latency rules (INV-10)

- Every tool responds without polling. `task_wait` wakes up on the first relevant event (`until: "any"`) or when all tasks finish (`until: "all"`).
- Handlers do no synchronous IO on the critical path. Writes go to `StoreWriter`, and the ack goes out after the batched commit (SLO-01).
- `handoff` and `message_agent` to a warm target trigger an immediate `session/prompt` (SLO-02).

## 4. Responses

- Short PT-BR text for the agent, plus `structuredContent` with the fields from the schema's `x-outputs` table.
- Errors with `isError: true` and an actionable message (e.g. "orçamento do run esgotado: peça ao dono com ask_user", i.e. "run budget exhausted: ask the owner with ask_user").
