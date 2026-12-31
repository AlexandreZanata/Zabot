# Zabot — enterprise programming orchestrator for Linux

**Enterprise programming orchestrator built for developers**, native to Linux, in C++17/Qt 6.8.3 + QML.
Zabot has no LLM loop of its own: it orchestrates **native agents** (Claude Code, Codex, Gemini CLI, OpenCode, Cursor,
Copilot, Qwen and others) via **ACP**, with **rotation** among them and **agent↔agent interaction in milliseconds**.
Each task runs in its own git worktree, inside a sandbox.

The visual and functional base comes from the **zabot 0.6.4-1** app: the **140 QML/JS files** (26,801 lines) in `ui/qml/`,
icons, logos, avatars, connectors, catalog and themes in `ui/assets/`, and the C++/Qt 6 backend of the 28 objects consumed by QML.
The architecture and UX reference is the new OpenCode client rebuilt as a native app, keeping Zabot's look.

## Architecture in one sentence

A per-user core (`zabotd`, under systemd --user) coordinates native agents with a **warm session pool**,
a **push bus** and a **rotation router**. The original QML UI becomes a thin client over JSON-RPC on a Unix socket.
Persistence in SQLite with a single writer and events; security through a kernel sandbox and layered policies.
We get there in phases: F0 foundation → F1 orchestrator MVP → F2 `zabotd` → F3 enterprise.

## Documentation (AI-first)

| Start with | For |
|---|---|
| [`AGENTS.md`](AGENTS.md) | Rules, context routing, commands and definition of done (for AI agents and people) |
| [`docs/ai/manifest.yaml`](docs/ai/manifest.yaml) | Product constants: identity, paths, binaries, latency targets, decisions |
| [`docs/architecture/overview.md`](docs/architecture/overview.md) | Processes and who talks to whom |
| [`docs/architecture/native-agents-and-rotation.md`](docs/architecture/native-agents-and-rotation.md) | Warm pool, bus, rotation and latency targets |
| [`docs/adr/`](docs/adr/README.md) | Accepted decisions |
| [`docs/plan/phases.md`](docs/plan/phases.md) | Plan and acceptance criteria |
| [`docs/baseline/current-state.md`](docs/baseline/current-state.md) and [`docs/status.md`](docs/status.md) | What the code looks like today and what has been verified |
| [`llms.txt`](llms.txt) | Index for LLMs |

## Repository layout

- `src/`: C++/Qt 6 backend (`src/main.cpp`, `src/core/`), with ACP agents, chat, rooms, channels (WhatsApp/Telegram/Discord via sidecars), routines, MCP connectors, built-in browser, provider usage, APT updater and terminal. It is a monolith today; the migration map is in `docs/ai/modules.yaml`.
- `ui/`: QML interface (`ui/qml/`, `Zabot` module, **frozen**), assets and connectors.
- `docs/`: target architecture, protocols with JSON Schema, ADRs, plan, machine-readable catalogs and playbooks.
- `CMakeLists.txt`: Qt 6 build.

Private preservation repo: `AlexandreZanata/ZaturoBot` (legacy Rust code in `arquivo/rust-legado-2026`/tag `pre-zabot-2026-12-18` and a snapshot of this base).

## Build and run

```bash
# Qt 6.8.3 with the modules the app uses (WebEngine, PDF, WebChannel, Positioning)
aqt install-qt linux desktop 6.8.3 linux_gcc_64 \
    -m qtwebengine qtpdf qtwebchannel qtpositioning -O /tmp/opencode/Qt

cmake -S . -B build -DCMAKE_PREFIX_PATH=/tmp/opencode/Qt/6.8.3/gcc_64 -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
./build/zabot
```

Useful variables:

- `ZABOT_DATA_DIR`: data directory. The default is `~/.local/share/zabot-orq` (ADR-0002); the folder of zabot 0.6.x is only read. Always use a temporary directory in tests.
- `ZABOT_SMOKE_TEST=1`: opens the window and exits after 1.5 s (smoke test).
- `ZABOT_TEST_PROMPT`, `ZABOT_TEST_AUTOAPPROVE`, `ZABOT_TEST_QUIT_MS`: verification hooks to send a prompt to the open agent, approve requests automatically and exit after N ms.

Install for your user, without root and next to zabot 0.6.x:

```bash
packaging/user/install.sh build /tmp/opencode/Qt/6.8.3/gcc_64 --import
```

Quick headless test:

```bash
ZABOT_DATA_DIR="$(mktemp -d)" ZABOT_SMOKE_TEST=1 QT_QPA_PLATFORM=offscreen ./build/zabot
```

## Notice

The visual/structural base references the original zabot app, whose trademarks and assets belong to their authors. The code in this
repository is the initial base of the new project.
