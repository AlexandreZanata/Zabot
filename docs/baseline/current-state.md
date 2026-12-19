---
id: baseline-current-state
title: Current state of the codebase (reconstruction)
status: current
updated: 2026-12-18
related: [arch-overview, docs/status.md]
---

# Current state of the codebase (reconstruction)

> Describes the code **as it is today** (monolith). The target architecture is in
> [`docs/architecture/`](../architecture/overview.md) and the migration map in
> [`docs/ai/modules.yaml`](../ai/modules.yaml).

## Repository structure

```
CMakeLists.txt              Qt 6 build (Quick, Controls2, Qml, Svg, Sql, Network)
src/main.cpp                creates the singletons and image providers, and loads the QML
src/core/Util.h             data paths, JSON read/write, resources
src/core/AppItems.h/.cpp    App, Ui, Background, Updates, Attention, AgentFolders, Actions
src/core/ImageProviders.*   image://icon, image://avatar, Avatars
src/core/MarkdownSupport.*  Markdown (blocks, plain text, highlighting, images, diagrams)
src/core/Bots.*             Bots (provider catalog + persisted agents + model)
src/core/Chat.*             Chat, MessagesModel, TerminalView
src/core/Features.*         Connectors, Setup, Routines, Drafts, Usage, Approvals, Rooms,
                            Runtimes, Knowledge, Store, Search, Activity, Consoles, Browsers,
                            channels (WhatsApp/Telegram/Discord)
ui/qml/                     140 recovered QML/JS files (original tree of the Zabot module)
ui/assets/                  icons, logos, avatars, connectors, catalog, themes, HTML pages
ui/qmltypes/                zabot_ui_qt.qmltypes (QML module contract)
docs/                       reverse engineering, architecture and status
```

## QML module `Zabot`

`CMakeLists.txt` registers the 140 files with `qt_add_qml_module(URI Zabot ...)` and
`Theme.qml` as a singleton (`QT_QML_SINGLETON_TYPE`). The app loads
`qrc:/qt/qml/Zabot/ui/qml/Main.qml`.

## Context properties (C++ singletons)

| QML name | C++ class | File | Role |
|---|---|---|---|
| `App` | `AppSingleton` | AppItems | theme (built-in/file), contrast, text scale, motion, language, `palette`, `chatColors`, `firstRun` |
| `Ui` | `UiState` | AppItems | `value/setValue` in `ui-state.json`, `navigate` (signal `navigateRequested`) |
| `Background` | `BackgroundSingleton` | AppItems | background/autostart/`quit()` |
| `Updates` | `UpdatesViewModel` | AppItems | update state machine (no updater in this build) |
| `Attention` | `AttentionSingleton` | AppItems | attention level per agent, `notice` signals |
| `AgentFolders` | `AgentFoldersViewModel` | AppItems | extra allowed folders (`agent-folders.json`) |
| `Actions` | `ActionsSingleton` | AppItems | copy, open folder/file/URL/terminal, preview |
| `Avatars` | `AvatarsSingleton` | ImageProviders | avatar list, palette, native color, eye rectangle |
| `Markdown` | `MarkdownSupport` | MarkdownSupport | `blocks`, `plainText`, `highlight`, `imageUrl`, `isWebLink`, `diagram` |
| `Bots` | `BotsViewModel` | Bots | agent list model + provider catalog + save/patch/export |
| `Chat` | `ChatViewModel` | Chat | topics, tabs, messages, sending, queue, pinned, context |
| `Connectors` | `ConnectorsViewModel` | Features | 13 connectors + custom ones, state, login |
| `Setup` | `SetupViewModel` | Features | CLI status/installation, accounts |
| `Routines` | `RoutinesViewModel` | Features | routines per agent (`routines/<bot>.json`) |
| `Drafts` | `DraftsViewModel` | Features | agent creation from a description |
| `Usage` | `UsageViewModel` | Features | usage per provider (off in this build) |
| `Approvals` | `ApprovalsViewModel` | Features | approvals/rules |
| `Rooms` | `RoomsViewModel` | Features | shared channels (`rooms.json`) |
| `Runtimes` | `RuntimesViewModel` | Features | managed runtimes and local models |
| `Knowledge` | `KnowledgeViewModel` | Features | instructions, memories and skills (`knowledge.json`) |
| `Store` | `StoreViewModel` | Features | store catalog (`store/catalog.json`) |
| `Search` | `SearchViewModel` | Features | search in `bt_chat` (SQLite) with `SearchResultsModel` |
| `Activity` | `ActivityViewModel` | Features | agent activity with `ActivityItemsModel` |
| `Consoles` | `ConsolesViewModel` | Features | terminals (off) |
| `Browsers` | `BrowsersViewModel` | Features | built-in browser bridge (off) |
| `WhatsApp`/`Telegram`/`Discord` | `ChannelViewModel` | Features | messaging channels (no sidecar; `present=false`) |

C++ types registered for QML: `TerminalView`, `MessagesModel` (module `Zabot` 1.0).

## Image providers

- `image://icon/<name>/<rrggbb>` — opens `:/assets/icons/<name>.svg` or
  `:/assets/logos/<name>.svg` (`logo-` prefix), replaces `currentColor` with `#rrggbb` and
  rasterizes with `QSvgRenderer` at the requested size (honors density via `sourceSize`).
- `image://avatar/<icon>/<color|native>/<body|eyes>` — uses the avatar SVGs (64×64) with
  groups `*-body`, `*-details` and `*-eyes`. `body` removes the eyes and applies the agent color
  (body in the color, details 30% darker); `eyes` isolates the eye group for the blinking
  effect in `Avatar.qml`.

## Data

- Data directory: `~/.local/share/zabot` (overridable via `ZABOT_DATA_DIR`).
- Agents: read/written in `bots/<id>.json` in the original format (format 1); extra UI
  fields (`pinned`, `muted`, `hidden`, `unread`) live in the same JSON.
- Chat: reads topics and messages from `zabot.db` (`bt_topics`, `bt_chat`). New messages,
  drafts, pinned items and topics created in this build go to `local-chat.json` (local
  overlay, without changing the original app's database).
- Provider state: `providers-state.json`; preferences: `prefs.json`; folders:
  `agent-folders.json`; knowledge: `knowledge.json`; routines: `routines/<bot>.json`;
  channels: `rooms.json`; runtimes: `runtimes-state.json`; accounts: `accounts.json`;
  connectors: `connectors/state.json` and `connectors/custom.json`.

## Screen menu (recovered QML, unchanged)

- **Agents**: list (`AgentList`), conversation (`ChatPage`, `MessageItem`, `Composer`,
  `MessageItem`/Markdown), creation (`CreatePage`, `BotForm`, `DraftPanel`), agent panel
  (`ToolsPanel`: `SettingsPanel` settings with Appearance/Providers/Language/Routines/
  Permissions/Memories/Skills/Instructions/Apps/Notifications/Advanced/Export, files,
  terminal, topics, browser, PDF).
- **Channels**: `ChannelPage`, `NewChannelDialog`.
- **Activity** (`ActivityPage`), **Store** (`StorePage`, `ConnectorPage`, `WhatsApp/Telegram/
  Discord`), **Settings** (`SettingsPage`: Appearance, Providers, Runtimes, Updates,
  etc.), **Global search** (`SearchDialog`), **Command palette** (`CommandPalette`),
  **First steps** (`FirstRunChecklist`), **Update** (`UpdateBanner`,
  `UpdateRequiredOverlay`).

## Build

```bash
cmake -S . -B build -DCMAKE_PREFIX_PATH=/tmp/opencode/Qt/6.8.3/gcc_64 -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
./build/zabot
```

Requirements: Qt 6.8.3 (Core, Gui, Qml, Quick, QuickControls2, Svg, Sql, Network,
WebEngineQuick, PdfQuick) and CMake 3.21+. The QtWebEngine/QtPdf/QtWebChannel/
QtPositioning modules come from the `aqt` installer (`-m qtwebengine qtpdf qtwebchannel qtpositioning`).
The original binary was compiled with Qt 6.8.3 and uses `font.features` (Qt 6.7+); with Qt 6.5,
`UsageProviderPanel.qml` does not load. The installation used here was obtained with
`aqt install-qt linux desktop 6.8.3 linux_gcc_64` (example path above).
`App.webEngine` and `App.pdfViewer` are `true`: the original built-in browser (`BrowserView.qml`,
QtWebEngine) and PDF viewer (`PdfPreview.qml`, QtQuick.Pdf) are used.
