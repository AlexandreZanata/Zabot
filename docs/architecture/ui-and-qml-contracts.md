---
id: arch-ui
title: UI and QML contracts
status: current
updated: 2026-12-18
related: [ADR-0001, INV-02, INV-03, INV-04, EXT-1, EXT-2]
---

# UI and QML contracts

The UI is the original QML: 140 files, module `Zabot`, loaded from `qrc:/qt/qml/Zabot/ui/qml/Main.qml`. The look is not rewritten. What changes is **what sits behind the 28 context objects**.

## 1. The 28 context objects

`Dev` (ADR-0022) is a 29th object, used only by `ui/qml/features/dev/`. It adds to the 28 and changes none of them.

"Members" = distinct members accessed directly from QML (count as of 2026-12-18). **UI** = stays local. **Proxy** = starts reading from the `ClientStore` and sending commands to the core.

| Object | Class [exists] | Current file | Members | Target |
|---|---|---|---|---|
| `Chat` | `ChatViewModel` (+ `MessagesModel`) | `src/core/Chat.*` | 71 | Proxy (`MessagesModel` stays in the UI) |
| `Bots` | `BotsViewModel` | `src/core/Bots.*` | 44 | Proxy |
| `Updates` | `UpdatesViewModel` | `src/core/AppItems.*` | 24 | Proxy (`UpdateService`) |
| `Connectors` | `ConnectorsViewModel` | `src/core/Features.*` | 22 | Proxy |
| `Setup` | `SetupViewModel` | `Features` | 21 | Proxy |
| `App` | `AppSingleton` | `AppItems` | 20 | UI |
| `Drafts` | `DraftsViewModel` | `Features` | 17 | Proxy (generates via a native agent) |
| `Runtimes` | `RuntimesViewModel` | `Features` | 16 | Proxy |
| `Rooms` | `RoomsViewModel` | `Features` | 15 | Proxy |
| `Routines` | `RoutinesViewModel` | `Features` | 14 | Proxy |
| `Usage` | `UsageViewModel` | `Features` | 11 | Proxy |
| `Actions` | `ActionsSingleton` | `AppItems` | 10 | UI |
| `Knowledge` | `KnowledgeViewModel` | `Features` | 9 | Proxy |
| `Browsers` | `BrowsersViewModel` | `Features` | 9 | UI (`browser` provider) |
| `Markdown` | `MarkdownSupport` | `src/core/MarkdownSupport.*` | 6 | UI |
| `Approvals` | `ApprovalsViewModel` | `Features` | 6 | Proxy (`PolicyEngine`) |
| `AgentFolders` | `AgentFoldersViewModel` | `AppItems` | 6 | Proxy (`fs.*` rules) |
| `Activity` | `ActivityViewModel` | `Features` | 6 | Proxy (task board) |
| `Search` | `SearchViewModel` | `Features` | 5 | Proxy (FTS5) |
| `Store` | `StoreViewModel` | `Features` | 4 | UI (catalog) + proxy (installation) |
| `Consoles` | `ConsolesViewModel` | `Features` | 4 | Proxy (`PtyService`) |
| `Background` | `BackgroundSingleton` | `AppItems` | 4 | UI + systemd units |
| `Avatars` | `AvatarsSingleton` | `src/core/ImageProviders.*` | 4 | UI |
| `Attention` | `AttentionSingleton` | `AppItems` | 4 | UI (derived from events) |
| `Ui` | `UiState` | `AppItems` | 3 | UI |
| `WhatsApp` | `ChannelViewModel` | `Features` | 2 | Proxy (`ChannelService`) |
| `Telegram` | `ChannelViewModel` | `Features` | 1 | Proxy |
| `Discord` | `ChannelViewModel` | `Features` | 1 | Proxy |

Registered types [exists]: `TerminalView` and `MessagesModel` (module `Zabot` 1.0). Image providers: `image://icon`, `image://avatar`.

## 2. ClientStore pattern (how the QML stays the same)

1. On connect, the proxy requests `state/snapshot` and subscribes via `events/subscribe` starting from `seq` (see [core-rpc](../protocol/core-rpc.md)).
2. **Synchronous getters** called by QML answer from the in-memory cache: `Routines.forBot`, `Rooms.history`, `Rooms.room`, `Setup.status`, `Setup.accounts`, `Connectors.all`, `Connectors.connector`, `Knowledge.notes`, `Chat.topics`, `Usage.provider`, among others.
3. **`revision` properties** already exist in `Connectors`, `Routines`, `Rooms`, `Knowledge` and the channels, and QML already re-queries when they change. Event arrives → cache updates → `revision++`.
4. **Commands** become asynchronous calls. Where QML expects an immediate return value, the proxy resolves it locally:

| Call | Return today | How the proxy resolves it |
|---|---|---|
| `Rooms.create` | id (`QString`) | Generates a ULID on the client and sends it with the command (idempotent) |
| `Routines.save` | `int` (validation) | Validates locally with the same rules; confirms via the event |
| `Consoles.open` | id (`QString`) | ULID on the client; the PTY is created in the core |
| `Rooms.folder` | path | Computed from the manifest (same uid) |
| `Chat.saveAttachment` | path | The UI copies the blob straight from disk (read-only) |

5. **Optimistic update** where QML expects an immediate effect (e.g. `Bots.patch`), rolled back if the core rejects it.
6. **Streaming:** `Chat.partial` and `partialBlocks` receive deltas aggregated every 33 ms (SLO-05). `MarkdownSupport` processes blocks off the UI thread.

## 3. Approved extension points (INV-02)

The only edits allowed in the 140 QML files. Each one requires its own ADR and before/after screenshots.

| ID | File | Lines | What goes in | Phase |
|---|---|---|---|---|
| EXT-1 | `ui/qml/Main.qml` | `areas` (l. 23), command palette (l. 350), area `Loader` (l. 589) | "Tarefas" (Tasks) area: run/task graph, PR/CI | F2 |
| EXT-2 | `ui/qml/features/bots/ToolsPanel.qml` | `entries` (l. 57) and page map in `open()` (l. 66) | "Alterações" (Changes) panel: diff, checkpoints, undo | F1 |

New screens live in `ui/qml/features/tasks/` and use only `Theme`, `components/` and existing icons.

## 4. Reuse without touching the QML

| Orchestrator need | Reused contract |
|---|---|
| List of running tasks | `Activity.items` (`kind="topic"`, `waiting`, `since`, `tool`, `stopTopic`) |
| Task conversation | The bot's topic (`Chat.topics`, `TopicTab`) |
| Multi-agent run | Room (`Rooms`, `ChannelPage`) |
| Per-agent rules | `bot.permissions` (`PermissionsPage`) |
| Failover between vendors | `bot.fallback` (`FallbackPage`, "Modelos de reserva" (backup models)) |
| Pre-warming | `Chat.warm()`, `Chat.warming` |
| Queue and priority | `Chat.queue`, `moveQueued`, `pauseQueue` |
| Incompatible update | `UpdateRequiredOverlay.qml` + `Updates.requirement` |
