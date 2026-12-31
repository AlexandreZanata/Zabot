---
id: core-rpc
title: core-rpc v1 protocol (UI/CLI ↔ zabotd)
status: current
protocol_version: "1.0"
updated: 2026-12-22
related: [ADR-0001, ADR-0006, arch-ui]
schema: docs/protocol/schemas/core-rpc.schema.json
---

# core-rpc v1 protocol

Contract between the clients (the `zabot` UI, `zabotctl`) and the core (`zabotd`).
- **F0–F1:** it is the in-process `CoreApi` interface (`InProcessCore`), with the same messages.
- **F2:** it moves onto the socket (`RemoteCore`).
- **Source of truth for the shapes:** [`schemas/core-rpc.schema.json`](schemas/core-rpc.schema.json).

## 1. Transport

| Item | Value |
|---|---|
| Socket | `$XDG_RUNTIME_DIR/zabot-orq/core.sock` (directory 0700, socket 0600) |
| Authentication | `SO_PEERCRED`: client uid = daemon uid |
| Framing | JSON-RPC 2.0, one message per line (NDJSON), UTF-8 |
| Maximum size | 16 MiB per message; large content goes by `sha256` reference |
| Direction | Bidirectional: the server also sends requests to the client (section 6) |

## 2. Handshake

The client's first message must be `core/hello`.

```json
{"jsonrpc":"2.0","id":1,"method":"core/hello","params":{
  "protocol":"1.0",
  "client":{"name":"zabot-ui","version":"0.7.0","instance":"01JFZ9…"},
  "capabilities":{"providers":["browser"],"coalesce_ms":33}
}}
```

```json
{"jsonrpc":"2.0","id":1,"result":{
  "protocol":"1.0",
  "server":{"name":"zabotd","version":"0.7.0"},
  "epoch":"01JFZ8…",
  "last_seq":48213,
  "features":["tasks","pool","router","rooms.turn_policies","browser_provider"]
}}
```

Different major → error `-32050 protocol_mismatch`; the UI shows `UpdateRequiredOverlay.qml`.

## 3. State: snapshot + events

1. `state/snapshot {models:[…]}` → `{seq, models:{…}}`: the read state that feeds the `ClientStore`.
2. `events/subscribe {from_seq, streams?}` → `event` notifications with increasing `seq`. The client keeps the last `seq` and resubscribes from it when reconnecting.
3. Durable events come from `ev_events` after the commit (INV-06). Catalog in [`docs/ai/events.yaml`](../ai/events.yaml).

```json
{"jsonrpc":"2.0","method":"event","params":{
  "seq":48214,"id":"01JFZA…","type":"orchestration.task_created",
  "stream":"task:01JFZA…","version":1,"at_ms":1766059200000,
  "payload":{"task_id":"01JFZA…","run_id":"01JFZ9…","title":"Implement parser","role":"implement"}
}}
```

**Snapshot models:**
`bots`, `topics`, `messages:<topic_id>` (on demand), `rooms`, `routines`, `connectors`, `setup`, `runtimes`, `usage`, `knowledge`, `approvals`, `activity`, `runs`, `tasks`, `pool`, `channels:<platform>`, `updates`.

## 4. Methods by namespace

ACP-style names: `namespace/verb_in_snake_case`. Every method that changes state accepts a `client_op_id` (ULID) for idempotency.

| Namespace | Methods | QML object served |
|---|---|---|
| `core` | `hello`, `ping` | — |
| `state` / `events` | `snapshot`, `subscribe`, `unsubscribe` | All (proxy) |
| `bots` | `save`, `patch`, `remove`, `duplicate`, `export`, `probe` | `Bots` |
| `chat` | `open_topic`, `new_topic`, `close_tab`, `enqueue`, `send_with_files`, `stop`, `answer`, `skip`, `resolve_app`, `pin`, `branch_from`, `cancel_request`, `queue_move`, `queue_take`, `queue_remove`, `queue_pause`, `queue_resume`, `ask_aside`, `save_draft`, `compact` | `Chat` |
| `agents` | `warm`, `pool_state`, `route_preview` | `Chat.warm`, `Activity` |
| `runs` | `create`, `cancel` | EXT-1 |
| `tasks` | `create`, `cancel`, `retry`, `resume`, `set_priority` | `Activity`, EXT-1 |
| `workspace` | `diff`, `checkpoints`, `revert`, `open_in_editor` | EXT-2 |
| `rooms` | `create`, `archive`, `reassign`, `stop`, `resume`, `reply`, `post`, `set_turn_policy` | `Rooms` |
| `routines` | `save`, `set_enabled`, `run_now`, `cancel`, `remove` | `Routines` |
| `approvals` | `decide` | `Approvals` |
| `policy` | `rules_add`, `rules_remove`, `folders_set` | `Approvals`, `AgentFolders` |
| `connectors` | `connect`, `disconnect`, `set_enabled`, `set_access`, `set_agent`, `login_begin`, `login_finish`, `login_cancel`, `custom_add`, `custom_remove` | `Connectors` |
| `setup` | `check`, `install`, `cancel_install`, `account_create`, `account_rename`, `account_remove`, `account_set_default`, `login_start`, `login_code`, `login_cancel` | `Setup` |
| `runtimes` | `install`, `update`, `remove`, `cancel`, `check`, `detect_local`, `set_managed_first`, `set_auto_update` | `Runtimes` |
| `usage` | `refresh`, `set_enabled` | `Usage` |
| `knowledge` | `instructions_save`, `note_add`, `note_remove`, `skill_save`, `skill_remove` | `Knowledge`, `Store` |
| `drafts` | `generate`, `cancel`, `edit`, `redo`, `accept`, `create` | `Drafts` |
| `search` | `query` | `Search` |
| `terminal` | `open`, `input`, `resize`, `close` | `Consoles` |
| `channels` | `link`, `cancel_link`, `set_setting`, `set_orchestrator`, `groups_load`, `group_add`, `contact_add`, `allowed_remove`, `set_read_only`, `approve`, `decline`, `pause`, `reconnect`, `disconnect` (with `platform`) | `WhatsApp`, `Telegram`, `Discord` |
| `updates` | `check`, `download`, `restart`, `cancel_restart`, `dismiss_banner` | `Updates` |
| `providers` | `register`, `unregister` | `Browsers` |
| `projects` | `list`, `add`, `clone`, `update`, `remove` | `Dev` |
| `sessions` | `open`, `reopen`, `get`, `send`, `stop`, `rename`, `close`, `changes`, `diff`, `undo`, `deliver`, `pull_request` | `Dev`, `DevSessionModel` |
| `team` | `get`, `set` | `Dev` |
| `agents` (dev mode) | `list`, `models` | `Dev` |
| `spaces` | `list`, `create`, `update`, `remove`, `add_account`, `login`, `status` | `Dev` |
| `github` | `accounts`, `repositories`, `login` | `Dev` |
| `approvals` (dev mode) | `list`, `decide` | `Dev`, `DevSessionModel` |
| `memory` | `status`, `install`, `search`, `read`, `recent`, `write`, `remove` | `Dev` |
| `disk` | `status`, `scan`, `clean` | `Dev` |
| `dev_settings` | `get`, `set` | `Dev` |

### 4.1 Dev mode [exists]

Methods of [ADR-0022](../adr/0022-dev-mode-projects-sessions-and-team.md) to ADR-0026, implemented in
`src/core/dev/DevService.cpp`. The app and `zabotctl` call them through `client::LocalCore`, the core in a thread of their own
process; `zabotctl dev <method> '{json}'` calls any of them.

| Method | Params | Result |
|---|---|---|
| `projects/add` | `path` or `github_repo`; `github_account?`, `init?`, `allow_write?` | The project |
| `sessions/open` | `project_id`, `mode?` (`project`, `temporary`, `readonly`), `title?` | The session |
| `sessions/reopen` | `receipt_id` | The session of the receipt, or a new one that goes on from its commit and branch |
| `sessions/get` | `session_id`, `after_seq?` | `session`, `messages[]`, `tasks[]`, `approvals[]` (with `can_remember`), `team`, and `usage[]` with `agent`, `account`, `turns`, `tokens` |
| `sessions/send` | `session_id`, `text` | Returns when the message is accepted; the answer arrives as notices |
| `sessions/undo` | `session_id`, `turn?` (0 = before the session) | `files[]`, `kept_in` (ref with what was undone) |
| `sessions/deliver` | `session_id`, `title?`, `summary?`, `draft?`, `include_everything?`, `restore_folder?` | `commit`, `branch`, `pr_url`, `pr_error`, `files[]`, `skipped[]`, `unpublished`; on error, `conflict` or `nothing` |
| `sessions/close` | `session_id`, `discard?` | `kept_in`; without `discard`, undelivered work in a copy answers `needs_discard` |
| `team/set` | `scope` (`global`, `project`, `session`), `scope_id?`, `entries[]` with `role`, `agent`, `space_id`, `model`, `effort`, `ultracode`, `failover`. An incomplete team is saved; a session needs `orchestrator` and `heavy` to start | — |
| `agents/models` | `agent`, `space_id?`. Opens a session without a prompt and puts each model on in turn, so it spends no quota | `models[]` with `id` (empty = the agent's own choice), `title`, `description`, `efforts[]`, `effort`, `ultracode`; `asked_at_ms`. `agents/list` returns the last answer of each login in `offers{space_id: …}` |
| `approvals/decide` | `approval_id`, `approve`, `remember?` | — ; `remember` is ignored when `can_remember` is false |
| `disk/scan` | `repositories?` | `items[]` with `path`, `bytes`, `removable`, `reason`. Changes nothing |
| `disk/clean` | `paths[]`, `own?`, `caches?` | `freed_bytes`, `results[]`. Every check runs again right before each deletion |

Dev mode sends ephemeral notices named `dev.*` (see [`events.yaml`](../ai/events.yaml)). Except for `dev.stream`, they carry
no content: they say what to read again.

## 5. Ephemeral notifications

Not persisted; aggregated by the server every `coalesce_ms` (default 33 ms), dropping intermediate values under pressure.

| Method | Params | Feeds |
|---|---|---|
| `turn/delta` | `session_key`, `text?`, `thought?`, `blocks?` | `Chat.partial`, `partialBlocks` |
| `turn/status` | `session_key`, `busy`, `activity`, `activity_text`, `current_tool`, `tools`, `turn_started` | `Chat.busy`, `tools`, `StatusLine` |
| `pool/state` | Pool entries (agent, account, state, warm since) | `Activity` |
| `terminal/output` | `console_id`, `data` | `TerminalView` |

## 6. Server-to-client requests

The client that registered `providers/register {kind:"browser"}` receives `browser/navigate`, `browser/snapshot`, `browser/act` and `browser/evaluate` (the hub tools of the same name) and responds with `{ok, text, image_png?}`. With no registered provider, the `browser_*` tools answer "indisponível" (unavailable) to the agent.

## 7. Errors

| Code | Name | When |
|---|---|---|
| -32700, -32600, -32601, -32602, -32603 | JSON-RPC standard | Parse, request, method, params, internal |
| -32001 | `not_found` | Entity does not exist |
| -32002 | `conflict` | CAS or version failure (e.g. `board_write` with `expected_version`) |
| -32003 | `denied_by_policy` | `PolicyEngine` denied it |
| -32004 | `budget_exceeded` | Run/task budget exhausted |
| -32005 | `unavailable` | Agent, account or provider unavailable |
| -32006 | `invalid_state` | Invalid state transition |
| -32050 | `protocol_mismatch` | Incompatible major version |
| -32060 | `draining` | `zabotd` draining for an update |
| -32070 | `overloaded` | Client output queue exceeded; resubscribe from the last `seq` |

`error.data` carries `{code_name, detail, retry_after_ms?}`.

## 8. Idempotency and ids

- **Ids:** ULIDs generated by the **client** for creations (`rooms/create`, `tasks/create`, `terminal/open`), which allows a synchronous return in QML.
- **Safe retries:** `client_op_id` is deduplicated for 24 h (`or_idempotency`, principal `client:<instance>`).

## 9. Backpressure

- Per-client output queue limited to 8 MiB.
- Ephemeral notifications: collapsed by key (the last one wins).
- Durable events are never dropped. If the queue overflows, the server sends `-32070 overloaded` and closes the connection, and the client resubscribes from the last `seq`.

## 10. Versioning

- `protocol` as `MAJOR.MINOR`. MINOR only adds (methods, optional fields, events); MAJOR breaks.
- `features` announces optional capabilities. The client ignores unknown fields.
- Changed something here? Update the schema and the contract tests in the same PR (INV-14).
