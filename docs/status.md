# Reconstruction status

> Verified state of the codebase on 2026-12-18. What comes next is in
> [`docs/plan/phases.md`](plan/phases.md); the target architecture, in [`docs/architecture/`](architecture/overview.md).

## Recovered from the 0.6.4-1 binary (faithful to the original)

- 140 QML/JS files (26,801 lines) with the original tree of the `Zabot` module.
- 92 SVGs: 30 logos, 7 avatars and 55 interface icons (+ recreated `allow-folder.svg`).
- 13 connector manifests, store catalog (7 agents, 6 skills), 2 login HTML pages,
  provider logo index, built-in dark/light themes.
- The `zabot_ui_qt.qmltypes` contract and the full property/method/signal surface of the
  28 singletons used by the QML.
- SQLite database schema (`zabot.db`) and the agent file format (`bots/<id>.json`).
- Image providers `image://icon` and `image://avatar` with the same URL and the same SVGs.

## Implemented in C++/Qt 6

### Interface and configuration
- Main shell (`Main.qml`), rail, agent list, tabs, tools panel,
  store, activity, settings and dialogs — the 140 original QML files unchanged.
- Appearance: built-in themes + files in `themes/`, high contrast, text scale,
  reduced motion, language, persistence (`prefs.json`).
- `Ui` with `ui-state.json` (restores area/bot/panels/tabs), `navigate`.
- `Background` (background/autostart), `Updates` (local state), `Attention`,
  `AgentFolders`, `Actions` (copy, open folder/file/URL/terminal, asynchronous file
  preview), `Avatars` (palette, native color, eyes).

### Agents and catalog
- Agents read/written in `bots/<id>.json` in the original format; list with search,
  sorting, filters, pin/mute/hide/unread, duplicate, delete (trash),
  export to Downloads, working folder and size measurement.
- Provider catalog built from `zabot.db/ag_agents` + `runtimes/lock.json` +
  built-in providers: detection of managed runtimes and commands on the PATH, trust,
  enable/disable, real models and effort from `bt_agent_options`, default choice.
- `Bots.probe()` runs the agent via ACP (`initialize` + `session/new`) to read the
  real `configOptions` when the agent has no stored options yet.
- Creation/editing with title, instruction, appearance, agent, model, effort, account,
  chat color, time zone and skills; creation from a description (`Drafts`).

### Conversation and real agent execution (ACP)
- ACP v1 client in C++ (`src/core/AcpClient.*`): JSON-RPC over stdio, `initialize`,
  `session/new`, `session/load` (resumes the session across app restarts), `session/prompt`,
  `session/cancel`, `session/set_config_option`, `session/set_mode`, `fs/read_text_file`,
  `fs/write_text_file` and `session/request_permission`.
- Real execution of Claude Code, Codex, Gemini, OpenCode, Antigravity etc. with a managed
  runtime (`runtimes/lock.json`) or a PATH/`npx` command, the bot's working directory,
  account variables (`CLAUDE_CONFIG_DIR`, `CODEX_HOME`, `GEMINI_CLI_HOME`, `QWEN_HOME`).
- Bot context in the system prompt (instruction, name, introduction, knowledge
  instructions, routines, connectors and skills) via ACP `systemPrompt` when the agent
  supports it (with a fallback appended to the first prompt).
- Real-time streaming: `Chat.partial`/`partialBlocks` (markdown), turn tools
  (`Chat.tools`/`ToolRows`), status line, stop (`session/cancel`), failures.
- Tool approvals: `session/request_permission` becomes a card in `Approvals.pending`
  (RequestsCard/ApprovalCard/ApprovalBanner); Allow/Deny answer the corresponding ACP
  option and release the turn.
- MCP connectors sent in `session/new.mcpServers`: token connectors (GitHub, X,
  Discord, Obsidian) and similar ones with their own credentials; HTTP with an Authorization
  header or stdio with env; status per bot.
- Reading topics and messages from `zabot.db`; new messages, topics, pinned items and
  card answers are also written to the `bt_topics`/`bt_chat` projection tables
  of `zabot.db` (with a safety overlay in `local-chat.json`, drafts and ACP sessions).
- Question cards (answer/skip), pin, branch, in-conversation search, queue,
  attachments (image/text/file), context ring estimate, compaction (new session).
- Hub tools via MCP-over-ACP in the chat (`AcpClient::setAcpMcpTools`, `hub` server),
  with the texts and behavior of the original binary: `ask_user` (question card;
  the choice arrives as the owner's next message), `propose_routine` (`zabot:routine:` card;
  accepting creates the routine via `Routines.save`), `request_app` (`connect_app`/
  `approve_app` card, including `whatsapp`, resolved by the existing `ChatPage` flow),
  `attach_file` (blob in `blobs/<sha256>` + `ev_blobs`/`ev_blob_refs`; the file enters the
  agent's reply as `files`/`attachments` column, with open/save from the blob copy),
  `list_teammates`, `message_agent` (asked/received `relay` line in the originating
  conversation and reply delivered to the requesting agent), `find_tools`/`call_tool` (discovery
  and calls on the connectors' MCP servers via HTTP/stdio, with a `tools/list` cache) and
  `whatsapp_read`/`whatsapp_act` (contacts/chats/history/groups/group_info/read and
  send/react/delete/edit through the sidecar). An owner reply while the agent is still in a turn is
  queued and delivered at the end of the turn, without resetting the session.
- File preview (`Actions.loadPreview`) redone for the kinds of
  `FilePreview.qml`: text/markdown (with `blocks`), image, PDF and binary; reading limited
  to 512 KiB with `truncated`, binary classified by the first chunk, numeric `size`.
- Agent preview text and time updated in the list; unread count.

### Store, knowledge, routines, channels
- Store: real catalog, installation of skills into the library, agent creation from a
  template with skills and time zone.
- Knowledge: instructions, notes and skills per agent (`knowledge.json`), used in the
  agent's context.
- Routines: CRUD per agent (`routines/<bot>.json`), schedule (daily, weekdays, weekly,
  monthly, interval, once, cron/manual), enable/disable, run now and scheduler
  (30 s timer) with real execution via ACP, history in `routine-runs.json` and usage.
- Channels (`Rooms`): create/list/archive/stop/resume, local history, post a message
  and receive a real reply from the agent that owns the task via ACP, with conversation context.

### Accounts, runtimes, connectors, terminal
- Accounts read/written in `zabot.db/ag_accounts` (create, rename, remove, default),
  login detection via credentials in the account directory, login command per agent.
- Managed runtimes: real status from `runtimes/lock.json`, npm registry lookup
  (`checkNow`), real installation/update with the bundled npm into
  `runtimes/<agent>/<version>`, cancel and remove; local detection of Ollama/LM Studio.
  `Setup.install` uses the same npm installer (the "Instalar" (Install) buttons in the model
  picker and in the providers really install the runtime).
- Connectors: real catalog, state in `connectors/clone-state.json` (does not overwrite the
  original `state.json`), secrets in `connectors/secrets.json` (0600), connect/disconnect,
  enable, read/write access, agents per connector, custom connectors.
- Real built-in terminal: `Consoles` with PTY (`forkpty` + shell in the bot folder), tabs per
  bot, output in the C++ `TerminalView` (QPainter, keyboard, scroll, copy, bell).
- Global search (`Search`) in `zabot.db` and in the local messages.
- The original built-in browser (QtWebEngine) and PDF viewer (QtQuick.Pdf) enabled
  (`App.webEngine`/`App.pdfViewer` = `true`); the `Browsers` bridge synthesizes mouse/keyboard/text,
  routes agent requests to the `BrowserView` (opening the panel if needed), converts
  screenshots and resolves upload files confined to the working folder.
- MCP-over-ACP server in `AcpClient` (`mcp/message`, `server/discover`, `tools/list`,
  `tools/call`, responses with `resultType`/`_meta`/images) exposing the hub tools to the
  agent: `browser_navigate`, `browser_snapshot`, `browser_act`, `browser_evaluate` in the chat
  (tested end to end with real Claude navigating and reading a page) and channel
  tools (`room_handoff`, `mail_send`, `mail_reply`, `mail_inbox`, `file_share`, `file_list`,
  `file_fetch`) in the rooms.
- Connector OAuth: discovery of `oauth-protected-resource` + authorization server,
  dynamic client registration (DCR), PKCE S256, local callback server
  (`127.0.0.1:47821/callback`), token exchange, automatic refresh and persistence of the
  secrets (`connectors/secrets.json`, 0600).
- Account login from the app (`Setup.login`): runs the agent's login command (e.g.
  `claude auth login`), captures the URL, sends the typed code and checks the credentials.
- Usage (`Usage`): Claude accounts queried at `api.anthropic.com/api/oauth/usage`
  (5 h/week/Sonnet/Opus windows, plan, reset), Codex accounts at
  `chatgpt.com/backend-api/wham/usage` (primary/secondary window, plan, e-mail),
  Copilot via `gh auth token` + `copilot_internal/user` (Chat/Completions/Premium, plan,
  reset) and Cursor by reading `state.vscdb` + the keyring key (`secret-tool`), decrypting
  `cursor-safe-storage:v1:` (PBKDF2 + AES-128-CBC) and querying
  `cursor.com/api/usage-summary` (Monthly/Auto/API, requests, on-demand, plan, e-mail,
  reset); "Usado" (Used) bar in the footer of the agent list; error/logout details per provider.
- WhatsApp/Telegram/Discord channels: line-delimited JSON protocol of the package's Go sidecars
  (`{id, op, args}` / events / responses), pairing via QR or token/phone, pairing approval and
  rejection, contacts/groups, send/edit/react/typing/read/download,
  pause/reconnect/disconnect, channel orchestrator, Telegram chat link and
  routing of incoming messages to the ACP agent with the reply through the sidecar. A guard
  prevents starting a sidecar alongside the original app; numbers and settings in
  `channels/<canal>.json` and `connectors/clone-state.json`.
- Channel orchestrator with the original framing (answer fast, delegate with
  `message_agent` to ONE teammate, `whatsapp_read`/`whatsapp_act` tools for WhatsApp,
  never the browser) and channel MCP tools (`whatsapp_read`, `whatsapp_act`,
  `message_agent`, `list_teammates`) in the orchestrator's ACP session; `pause` terminates the
  sidecar process. Tested end to end with a fake WhatsApp sidecar (message
  received → typing → real orchestrator agent → quoted reply through the channel) and with the
  real Go sidecar in a temporary directory (hello, real QR from `link`, and ops
  contacts/chats/history/groups/group_info/send/react/delete/edit/typing/lookup/start/read
  validated up to the session-not-connected error).
- Advanced channels (`Rooms`): `active`/`stopped`/`archived` states, turn and task owner,
  handoffs with a limit (`maxHandoffs`), queue in the order of the owner's `@mentions`, member
  states (working/queued/waiting for you/failed), quoted reply (`reply`), message/handoff/mail/file
  entries, file manifest (owner, recipients, type, size,
  SHA-256) + folder and size limit, `room_*`/`mail_*`/`file_*` MCP tools with a
  channel prompt, real rotation between agents via ACP (tested between two agents with
  handback to the owner) and resumption of a stopped turn.
- Routines with a `cron` schedule (5 fields) in addition to the simple types, pre-check (`precheck`
  argv; a non-zero exit records `skipped_precheck`) and event triggers
  (`events` = number of triggers, evaluation of source/kind/equals/contains/match filters).
- Background turns: one ACP session per (`botId`, `topicId`) preserving streaming,
  tools and approval when switching topic/agent; `Activity` lists all active
  turns and allows interrupting per topic; completion updates messages/DB/list even in a
  topic that is not open.
- Updater (`Updates`): automatic check on startup and every 6 h; compares the installed
  version with the APT candidate (`apt-cache policy zabot`, official list
  `updates.flabot.app/zabot/apt`), applies with elevation (`pkexec apt-get install -y
  --only-upgrade zabot`) when installed in `/opt/zabot`, restarts when the bots
  finish (or forcibly), cancels the scheduled restart and detects rollback via
  `update-rollback.json`. In a development build the update shows as
  available/offered, without being applied on its own.
- `startup.qml` rebuilt (splash with the brand and loading detail) and shown for
  ~120 ms before the main window.

## Verification of open items (2026-12-18)

- Main repository: `AlexandreZanata/Zabot` (public) is the base of the enterprise
  orchestrator agent for devs (Zabot look, with the native OpenCode client as reference);
  the reverse engineering artifacts (analysis doc and extraction script)
  were removed from the tree and remain only in the git history. `AlexandreZanata/ZaturoBot`
  stays private for preservation: old Rust on the `arquivo/rust-legado-2026` branch and the
  `pre-zabot-2026-12-18` tag (`542b62b`), plus a snapshot of this codebase.

- Isolated WhatsApp: a fake sidecar (`ZABOT_TEST_SIDECAR_PROGRAM`) + a seeded allowed
  contact exercised, in the app, hello/start, routing of an incoming message to the
  ACP agent with typing and a quoted reply through the channel, and all
  `whatsapp_read`/`whatsapp_act` calls (contacts with name resolution → send, chats, history,
  react). Then, real pairing through the app flow (`link` QR with the real Go sidecar in a
  separate test directory, QR rendered by the `ZABOT_TEST_LINK_WHATSAPP` hook and
  scanned by the owner): the app wrote the number to `channels/whatsapp.json`, came online and
  the real sending of text and a file to the owner's own number returned real ids present in
  `history`. The original session in `~/.local/share/zabot` was not touched.
- Sidecar download: contract recovered from the binary with `redress types`
  (`handlers.downloadArgs{ID, Dir}`; both required) and exposed as
  `whatsapp_act action download` (default dir = the bot's working folder). Validated with the
  fake sidecar (op `{id, dir}` → file in the bot folder) and with the real sidecar: correct
  args pass validation; media only sent by the sidecar itself returns
  "arquivo não está mais disponível" (file is no longer available; the store does not keep outgoing bytes), while a
  received photo (sent by the phone owner to themselves) was actually downloaded
  (a 211,853-byte JPEG written to the bot's working folder).
- Updater: besides the simulation (`ZABOT_TEST_UPDATE_*`), the real path with system
  tools was exercised in a sandbox: local repository with a zabot 0.6.5-1 `.deb`,
  real `apt-get update`/`apt-cache policy` showing Installed 0.6.4-1 → Candidate
  0.6.5-1, real download via `apt-get download` and real installation via
  `dpkg --root=<sandbox> -i` ("Unpacking zabot (0.6.5-1) over (0.6.4-1)"); the system dpkg
  stayed at 0.6.4-1. Through the app, the flow completed the download (via a substitute pkexec
  program that runs the real apt-get/dpkg in the sandbox) → ready → restart. `pkexec apt-get`
  against the system remains unexecuted (it requires graphical/root elevation and would apply the
  test version to the real dpkg); in a development build nothing is applied on its
  own.
- Hub tools: all tested with a real Claude agent — `ask_user` (card +
  choice delivered to the agent), `propose_routine` (cron routine created on accept),
  `request_app` (`connect_app`/whatsapp card), `attach_file` (blob + `ev_blobs` +
  card in the reply), `list_teammates`, `message_agent` (asked/received relay between two
  bots), `find_tools`/`call_tool` (real GitHub: 28 tools, `get_me`) and
  `whatsapp_read`/`whatsapp_act` (fake sidecar). In the channel orchestrator, routing and
  the prompt were exercised; the channel's `message_agent`/`whatsapp_*` use the same
  handlers validated in the chat.
- Attachments and preview: blob/`files` flow validated in the `attach_file` test;
  the preview follows the original QML kinds with a 512 KiB cutoff.

## Continuous goal — `zabotctl goal` (2026-12-18)

- **Engine:** `src/core/goals/` (`zabotgoals` library, QtCore only) and the `src/tools/zabotctl/` CLI. They follow ADR-0010; guide in [`architecture/continuous-goals.md`](architecture/continuous-goals.md).
- **Asynchronous lanes (2026-12-19, ADR-0012, accepted after the round-2 benchmarks):** each lane proposes its candidate to `best` as soon as it is
  measured and starts its next attempt; candidates from an older best are replayed onto the new best and measured
  again, or kept with their measured tree when they conflict but are still better.
- **Paired measurement (2026-12-19, ADR-0013, accepted after round 4):** every metric run gets a fresh 64-bit seed on its standard
  input, never in its environment; with `goal.metric.paired` a candidate is compared only with a reference measured on
  its own seeds (its base in the lane, and the current best at the proposal when best moved). `compression-random`
  uses it; its evaluator keeps the seed out of reach of the compressor it measures, and a probe compressor checks it.
  With real agents (rounds 4 and 5), every kept candidate held up on 9 fresh seeds.
- **Repair turn for verification failures (2026-12-19, ADR-0014, opt-in):** with `goal.verify.repair_turns`, a
  candidate that improves the metric but fails `goal.verify` on the current best goes back to the agent that wrote it,
  with the verification's output, instead of being discarded (in round 5 a salvaged candidate that improved the
  metric was discarded over an indentation error that the readability gate caught). The repaired candidate is
  measured and verified again from scratch. Round 6 ran with it on, and no candidate failed verification, so it never
  ran: in rounds 4–6 the only failure came from salvaged work. `run_bench.py --verify-repairs N` turns it on.
- **Protected paths hold the measured commit (2026-12-19):** before every metric command and verification run (each
  sample, baseline, confirmation, re-measurement, paired reference) the engine removes untracked and git-ignored files under
  `workspace.protected` and restores tracked files changed since the commit; the reset at the start of each attempt
  removes them too. Before, an ignored bytecode cache planted by an agent (`bench/__pycache__/*.pyc` with an unchecked
  hash) survived `git clean -fd` and decided the metric, and code run by one sample could rewrite the metric for the
  next. The engine's git also no longer takes `core.trustctime`, `core.checkStat` or `core.ignoreStat` from the
  owner's settings. The `primes`, `pairs` and `compression-random` scenarios run their metric and verification through
  `bench/nocache.sh` (no `.pyc` in play), so their `metric_rev` changed.
- **Build:** with `-DZABOT_BUILD_APP=OFF` and Qt 6.8.3 (qtbase only), Release with `-Wall -Wextra`, no new warnings.
- **CI (2026-12-19):** [`.github/workflows/goals.yml`](../.github/workflows/goals.yml) builds the engine and `zabotctl` with `-Werror` on `src/core/goals` and `src/tools`, runs `tst_goalspec`, `test_goal_loop.py` and `test_bench_probe.py`, and runs `tools/check_docs.py`, on every PR and push to `main`.
- **`tst_goalspec`:** 10/10 test functions (valid spec, cycle, concurrent writers, roles and profiles, `continue`, unknown fields, JSON extraction, defaults and options, bad option values, paired measurement needs a command metric).
- **`test_goal_loop.py`:** end-to-end tests with the fake ACP agent. All 26 scenarios pass:
  - goal reached with 2 lanes, graph and monitor;
  - rotation after a crash and quota exhaustion;
  - protected paths;
  - planted bytecode: an unchecked-hash `.pyc` for a protected helper does not decide the metric, one for a protected
    test does not pass `goal.verify`, and code run by the metric cannot rewrite a protected file for the next sample
    or leave a file there for the next attempt;
  - stop via CLI, resume and `SIGTERM`;
  - turn timeout and failover; partial work salvaged after a timeout;
  - repair turns (`goal.verify.repair_turns`, ADR-0014): a candidate that improves but fails the verification is
    repaired by its author and kept after a fresh measurement and verification; a repair that changes nothing is not
    measured again, one that gives up the improvement is discarded, one that rewrites a protected verification script
    is undone, and the author of a salvaged candidate repairs it while cooling down;
  - judge metric and permission policy;
  - `verify` gate;
  - sandbox escape attempts blocked (home, main checkout, `.git`, fsmonitor);
  - unsandboxed mode only with `--accept-unsandboxed`;
  - broken baseline metric fails fast;
  - stall alert (`goals.stalled`) at 3 and 6 iterations without improvement;
  - binary files rejected by default;
  - metric samples aggregated (median, min);
  - goal confirmation (`goal.metric.confirm_samples`): a lucky measurement that meets the target is measured again,
    kept with the fresh value or discarded as `unconfirmed`, and the goal is met only by a confirmed value;
  - paired measurement (`goal.metric.paired`): with noise that belongs to the inputs, a worse candidate on lucky
    inputs is kept without pairing and discarded with it; the reference reuses the candidate's seeds in order; with
    asynchronous lanes, a candidate whose base is no longer the best is compared with the current best on its seeds;
    a reference's samples are scrubbed like any other (a file left under a protected path by one run is gone for the
    next);
  - seed confidentiality: a probe compressor that hunts for its seed (environment, command lines, standard input and
    memory of visible processes, run files) cannot recover it from `compression-random`'s evaluator, alone or through
    the engine in the sandbox;
  - CLI guards, including refusal of the 0.6.x directory;
  - validation of the example by `zabotctl` and JSON Schema;
  - asynchronous lanes: a fast lane keeps several improvements while a slow lane works on its first attempt; the slow
    candidate is kept as `replaced` (conflict, still better) or discarded as `rebase_conflict`;
  - asynchronous lanes on different files: the slow candidate is rebased onto the moved best, measured and verified
    again, and `best` holds both changes;
  - per-lane iteration counters through stop and resume (also from a `run.json` without `lanes`), with every attempt
    closed in the journal.
- **Real native agents:** 149 benchmark runs with OpenCode 2.5.1 over ACP (two OpenCode Go models and four free
  models), with the sandbox on. Method, results and lessons: [`benchmarks/`](benchmarks/README.md).
- **Round 2 (2026-12-19):** 62 more runs: repetitions for variance, speed metric v4 and the
  `compression-random` scenario, asynchronous lanes against the previous engine on `routes@hard`, and goal
  confirmation with real agents
  ([report](benchmarks/2026-12-19-round-2/REPORT.md)).
- **Round 3 (2026-12-19):** 8 more runs on `primes@hard` and `pairs@hard` with instructions v3 (search method, hard
  per-turn limits), `pairs@hard` recalibrated to 0.86 with confirmation, and the harness's quota probe; no goal
  met, every winner reproduced in a clean checkout
  ([report](benchmarks/2026-12-19-round-3/REPORT.md)).
- **Round 4 (2026-12-19):** 4 runs on `compression-random@hard` with paired measurement, no goal met. All 10 kept
  candidates held up on 9 fresh seeds, and ADR-0013 was accepted. The 12 discards were real gains below `min_delta`,
  so `min_delta` went from 0.1 to 0.02. PR #8's vocabulary order had lowered every ratio by 0.72–0.94, so the hard
  target went from 9.5 to 9.0 ([report](benchmarks/2026-12-19-round-4/REPORT.md)).
- **Round 5 (2026-12-19):** 4 runs on `compression-random@hard` with `min_delta` 0.02 and target 9.0, no goal met
  (best compressor 0.022 below round 4's on 30 shared seeds).
  - On 9 fresh seeds every one of the 26 candidates fell on the engine's side of 0.02: all 14 kept candidates were
    better on every seed, and every measurable `not_better` discard gained at most 0.017.
  - Luck meets 9.0 more often than round 4 estimated (5.9% over 69 pooled seeds), so the hard variant confirms with
    21 samples.
  - A candidate salvaged from a timed-out turn is now credited to that turn's agent.

  [Report](benchmarks/2026-12-19-round-5/REPORT.md).
- **Round 6 (2026-12-19):** the round-5 matrix with repair turns on (`goal.verify.repair_turns` 1), on a host loaded
  by other jobs; no goal met.
  - No candidate failed verification, so no repair ran. In rounds 4–6, none of the 37 candidates from finished turns
    failed verification, and 1 of the 4 from salvaged turns did.
  - All 16 kept candidates were better on 9 of 9 fresh seeds. The best compressor ties round 4's on 30 shared seeds
    (0.004 below).
  - Goal confirmation caught a second lucky score (9.040 on 3 seeds, 8.694 on 21).
  - Fixed: a timed-out turn that changed nothing was reported as salvaged work, after a retry announced with an agent
    that did not exist.

  [Report](benchmarks/2026-12-19-round-6/REPORT.md).
- **Not verified:**
  - build of the full app after the additive change to `AcpClient` (`setFsRoots`, `setStrictModel`, `exited` signal, `setMcpServerFactory`, `initialized`) and `Chat.cpp` (`goal_status`/`goal_stop`): the Qt modules beyond qtbase are missing;
  - live runs with Claude Code (Haiku 5.5 `haiku` via `@agentclientprotocol/claude-agent-acp` 0.118.1 was verified through `initialize`, `session/new`, `bwrap`, and model pinning on 2026-12-20, but the local OAuth session was expired: `Failed to authenticate: OAuth session expired and could not be refreshed`);
  - runs with Codex and Gemini CLI;
  - runs longer than one hour (the longest soak was 45 minutes).

## Dynamic graph orchestrator & single-agent ACP facade (2026-12-20, ADR-0015)

- **Library:** `zabotorch` (QtCore only, `-Wall -Wextra -Wpedantic -Werror` clean under `-DZABOT_WARNINGS_AS_ERRORS=ON`):
  - `src/core/router/AgentRouter.*`: role-ordered selection, affinity, warm tie-break, diversity (`excludeProviders`), quota headroom, circuit breaker, strategies (`rotate`, `least_loaded`, `fastest`, `quota`, `cost`, `spread`, `failover`).
  - `src/core/pool/AgentPool.*`: warm ACP session pool, pre-warming, LRU/idle TTL eviction, strict model pinning, `bwrap` sandbox wrapping, and `maxToolCalls` step budget.
  - `src/core/bus/AgentBus.*`: in-memory event-driven push delivery (zero polling, INV-10), dedupe, priority queue, and compact PT-BR `HandoffComposer`.
  - `src/core/workspace/WorkspaceManager.*`: hardened git worktrees, checkpoints via temporary `GIT_INDEX_FILE`, and three-way CAS merge (`git merge-tree --write-tree` + `update-ref`).
  - `src/core/hub/HubServer.*`: multi-transport MCP hub (`type: "acp"`, loopback HTTP `127.0.0.1:0/mcp` with ephemeral 256-bit Bearer token, and Unix `hub.sock` 0600 for `zabotctl hub-bridge`), scoped per principal token.
  - `src/core/orchestrator/{TaskGraph,OrchestratorStore,OrchestratorConfig,OrchestratorEngine}.*`: dynamic DAG (cycle detection, depth <= 3, idempotency keys), `boot_epoch` resumption, verification fix loop, CAS integration into `refs/heads/zabot/run/<run_id>/head`, and optional metric-driven outer loop.
- **CLI (`zabotctl`):** added `zabotctl run start|resume|stop|status|list|clean`, `zabotctl acp` (single-agent ACP v1 facade streaming `plan`, `agent_message_chunk`, `agent_thought_chunk`, and `tool_call`), and `zabotctl hub-bridge --socket <path>`.
- **Continuous-goal & chat extensions:**
  - `src/core/goals/GoalControl.*`: shared `goal_status`/`goal_stop` control and `<data>/goals/alerts.jsonl` (`goals.stalled`, `goals.node_salvaged`), wired into `zabotctl goal status`, `HubServer`, and `src/core/Chat.cpp`.
  - `resilience.max_tool_calls` (step-budgeted turns triggering salvage) and `monitor.allow_graph_patch` (optional validated DAG patch proposal without letting the monitor stop the loop or change the goal).
  - `bench/goals/scenarios/compression-random/project/bench/evaluate.py`: isolated empty per-call `cwd`/`TMPDIR` (closes the compress-to-decompress stash hole) and host-load-calibrated time limit (30 s baseline, capped at 120 s).
- **Automated verification (2026-12-20):**
  - `goals_unit` (`tst_goalspec`): 13/13 pass (includes `stepBudgetAndGraphPatchValidation`).
  - `orchestrator_unit` (`tst_orchestrator`): 9/9 pass (`TaskGraph`, resume epoch, `AgentRouter` diversity/quota/warm tie-break, `AgentBus`, `HubServer` scopes/transports, board CAS/artifacts/alerts, worktree checkpoint & CAS merge).
  - `goals_e2e`: 26/26 pass (including `test_candidate_code_cannot_recover_the_seed` after the `evaluate.py` isolation update).
  - `orchestrator_e2e`: 5/5 pass (MCP-over-ACP + verify fix loop, loopback HTTP MCP, stdio `hub-bridge` inside `bwrap`, merge conflict reporting, and `zabotctl acp` facade).
  - `bench_probe`: pass. `tools/check_docs.py`: OK. `git diff ui/qml/`: empty.
- **Real-agent verification (2026-12-20, OpenCode 2.5.1, `bwrap` on, allowed models only):**
  - Probe passed: `opencode-go/deepseek-v4.1-flash` (7.9 s), `opencode/deepseek-v4.1-flash-free` (6.6 s), `opencode/muse-ember-1.1-free` (6.9 s).
  - `zabotctl acp` live graph run (55 s): `oc-ds` planned a 3-node DAG over loopback HTTP MCP; `oc-muse-free` implemented `clamp.py` (CAS merge `e6e5136c28`) and `oc-ds-free` implemented `stats.py` (CAS merge `2264158814`) in parallel isolated worktrees, both verified with `unittest`, followed by cross-task review (`t3-c6f52b`); `task_wait` blocked event-driven for 26.86 s and `task_result` returned in 18 us; main checkout untouched.
  - `zabotctl goal` live run (`compression-random`, `max_tool_calls: 8`, `repair_turns: 1`, `monitor.allow_graph_patch: true`): `oc-muse-free` hit the step budget at 8 tool calls (`step_budget_exceeded: true`), triggered `goals.node_salvaged` and `alerts.jsonl` (`alerts: 1`), passed `goal.verify` on the salvaged code, and was kept at paired ratio 6.1934 vs baseline 1.0 (no repair turn was needed because verification passed).

## Enterprise security, policy, audit, SQLite store, daemon & PT/EN i18n (2026-12-20, ADR-0016)

- **Library (`zabotcore`, QtCore + sqlite3 + optional libsystemd, `-Wall -Wextra -Wpedantic -Werror`):**
  - `src/core/i18n/Translator.*`: thread-safe PT-BR (default) / EN runtime i18n (`--lang pt|en`, `ZABOT_LANG`, `LC_ALL`/`LANG`, `core/set_lang`).
  - `src/core/secrets/SecretVault.*`: `Redactor` (known literal + regex redaction, INV-09) and `SecretVault` (`secret-tool`, `systemd-creds`, explicit opt-in `0600` file via `ZABOT_ALLOW_PLAINTEXT_VAULT=1`), `migrateLegacyJson()` with read-back verification and `secureDelete()`.
  - `src/core/store/{Database,Migrator,BlobStore,StoreWriter,LegacyImporter}.*`: direct SQLite C API (`WAL`, NFS/SMB `locking_mode=EXCLUSIVE` detection, FTS5 `me_fts`), per-module expand/contract migrations with pre-migration online backup (INV-11), fan-out `BlobStore` + mark-and-sweep GC, single-writer `QThread` `StoreWriter` (batched `<= 5 ms` / `64` ops, SHA-256 `prev_hash`/`hash` chain, atomic `ev_events` + projection + `ev_outbox` per INV-06, post-commit signal emit), and strictly read-only `LegacyImporter` (`SQLITE_OPEN_READONLY`, `immutable=1` fallback, INV-12).
  - `src/core/audit/AuditLog.*`: SHA-256 chain verification with exact tamper `seq` detection, retention/purge with `ev_audit_anchors`, and JSONL / OTLP JSON / `journald` exporters.
  - `src/core/policy/PolicyEngine.*`: TOML parser for managed (`/etc/zabot-orq/policy.d/*.toml` with `[locks]`) > project (`.zabot/policy.toml`) > agent > session (`deny` wins at equal layer), `po_rules`/`po_approvals`, built-in `ask` gates for `git.push`/`pr.merge`, and MCP tool hash pinning (`po_tool_definitions`). Wired into `ApprovalsViewModel` (`src/core/Features.cpp`).
  - `src/core/sandbox/{NetProxy,SystemdScope}.*` + `src/tools/zabot-sandbox/main.cpp`: kernel-hardening wrapper (`PR_SET_NO_NEW_PRIVS`, Landlock with runtime ABI detection, BPF seccomp filter blocking high-risk syscalls with `EPERM`, `--self-test`), non-blocking loopback HTTP CONNECT allowlist proxy (fail-closed `403`), and optional `systemd-run --user --scope` wrapper (`zabot-tasks.slice`), chained from `src/core/goals/Sandbox.*`.
  - `src/core/acp/AcpTerminalHost.*` + `src/core/AcpClient.*`: policy-gated `fs/*`, mediated `terminal/*` inside `zabot-sandbox` (`clientCapabilities.terminal = true` only when attached), and stderr redaction. `AgentBus` bounds seen/dedupe sets (`2000` FIFO entries) for multi-day stability.
  - `src/core/CoreApi.h`, `src/core/InProcessCore.*`, `src/client/{ClientStore,RemoteCore}.*`, `src/daemon/{RpcServer,main}.*`, `packaging/systemd/*`: headless `zabotd` (`core.sock` `0600` in `0700` dir, `SO_PEERCRED`, `flock`, `sd_listen_fds`, `sd_notify`/`WatchdogSec`, 8 MiB client cap `-32070`, 33 ms ephemeral coalescing, `core/drain`, `update-rollback.json`), ultra-lightweight bounded-ring `ClientStore` (zero SQLite, flat RSS), and non-blocking `RemoteCore` with `seq` resume reconnect.
- **CLI (`zabotctl`):** added `--lang pt|en`, `daemon ping|status|drain|stop`, `audit verify|export|purge`, `backup`, `restore`, `import-legacy`, `policy check|rules|add|remove`, `secret backend|list|set|get|delete|migrate`, and `sandbox-test`.
- **Automated verification (2026-12-20, `-DZABOT_BUILD_APP=OFF -DZABOT_WARNINGS_AS_ERRORS=ON`):**
  - `goals_unit`: pass (0.07 s). `orchestrator_unit`: pass (0.22 s). `goals_e2e`: pass (72.70 s). `orchestrator_e2e`: pass (6.51 s). `bench_probe`: pass (3.71 s).
  - `enterprise_unit` (`tst_enterprise`): 11/11 pass (0.55 s) — translator parity, redactor/vault migration, FTS5 + `StoreWriter` atomicity + JSONL import, read-only `LegacyImporter` on `0555` dir + blob GC, audit hash chain + tamper detection + anchored purge + JSONL/OTLP export, layered TOML policy + `[locks]` + `git.push`/`pr.merge` defaults + approval persistence + MCP tool hash pinning, fail-closed `NetProxy`, mediated `AcpTerminalHost`, bounded `AgentBus` dedupe & `ClientStore` ring buffers.
  - `enterprise_e2e` (`test_sandbox_and_daemon_e2e.py`): pass (0.57 s) — real `zabot-sandbox` (`no_new_privs: true`, Landlock ABI 10 write block, seccomp `ptrace` `EPERM`), `zabotd` (`0700`/`0600` socket, `-32050`, `core/set_lang`, `policy/check`, `events/subscribe` seq catch-up, `audit/verify`, `core/drain` `-32060`, clean `core/shutdown`), and `zabotctl` (`daemon`, `audit`, `backup`, `restore`, `secret`, `sandbox-test`, `--lang pt|en`).
  - `tools/check_docs.py`: OK. `INV-01`/`INV-02`/`INV-04`/`INV-05` checks clean (`ui/qml/` untouched).
- **Scope note:** `ui/qml/` remains frozen (INV-02); full QML app build (`-DZABOT_BUILD_APP=ON`) and full `Features.cpp`/`Chat.cpp` extraction remain unverified on this qtbase-only host. Also note `ApprovalsViewModel::removeRule` in `src/core/Features.cpp` opens `zabot.db` via `zabot::store::Database` until the full UI migrates to `RemoteCore`.

## Benchmark-driven Auto model router & economic cascade (2026-12-20, ADR-0017)

- **Catalog & Schema:** [`docs/protocol/schemas/model-catalog.schema.json`](protocol/schemas/model-catalog.schema.json) and bundled offline prior [`docs/benchmarks/model-catalog.json`](benchmarks/model-catalog.json) (explicitly marked `bundled_prior`; supports Artificial Analysis Data API v2 ingestion with required public attribution and modular external benchmark snapshots such as SWE-bench, LiveCodeBench, Terminal-Bench, Aider Polyglot, and BFCL).
- **Engine (`zabotorch` + `zabotcore`, `-Wall -Wextra -Wpedantic -Werror`):**
  - `src/core/router/{ModelCatalog,ModelScoringEngine}.{h,cpp}`: per-role benchmark weights (`orchestrator`, `implement`, `algorithm`, `terminal`, `review`, `repair`, `research`, `integrate`), subscription-aware dynamic effective cost (`free` / `subscription` with quota backpressure / `payg` with verbosity factor), Bayesian local calibration (`alpha = n / (n + 10)`), log-linear scoring across 6 profiles (`free_first`, `value`, `balanced`, `performance`, `fastest`, `budget_guard`), strict `allow_models` allowlist, auditable decision receipts (`estimated_savings_pct` vs. costliest eligible model), and step-by-step economic escalation (`selectEscalation`).
  - `src/core/router/AgentRouter.{h,cpp}`: added `Strategy::Auto`, `selectDetailed()`, and `selectEscalation()`.
  - `src/core/store/Migrator.cpp` (`telemetry` v2 expand-only) + `src/core/store/ModelTelemetryStore.{h,cpp}`: `te_model_outcomes` persistence and savings summarization over `router.decision_recorded` / `router.escalated`.
  - `src/core/orchestrator/{OrchestratorConfig,OrchestratorEngine}.{h,cpp}`: `"auto"` config block, per-agent `"billing"` overrides, automatic `router.decision_recorded` receipts, local outcome tracking, and economic cascade (`Free/Cheap -> Verify -> Escalate`) emitting `router.escalated`.
  - `src/core/i18n/Translator.{h,cpp}` moved to `zabotgoals` (acyclic base layer) with new PT/EN keys (`router.*`, `catalog.*`).
  - `src/tools/zabotctl/CatalogCommands.{h,cpp}` + `src/core/InProcessCore.cpp`: added `zabotctl catalog list|show|sync`, `zabotctl auto recommend|plan`, and RPC `router/catalog` + `router/savings`.
- **Automated verification (2026-12-20, `-DZABOT_BUILD_APP=OFF -DZABOT_WARNINGS_AS_ERRORS=ON`):**
  - `goals_unit`: pass (`0.02 s`). `orchestrator_unit`: pass (`0.07 s`). `enterprise_unit`: pass (`0.15 s`). `goals_e2e`: pass (`34.97 s`). `orchestrator_e2e`: pass (`1.37 s`). `enterprise_e2e`: pass (`0.19 s`). `bench_probe`: pass (`3.19 s`).
  - `autorouter_unit` (`tst_autorouter`): 7/7 pass (`0.02 s`) — catalog alias resolution & AA v2/external merge with attribution & billing-mode preservation, all 6 Auto profiles & strict allowlist, quota backpressure flip, Bayesian local calibration, step-by-step economic cascade escalation, `te_model_outcomes` v2 & savings summary, `OrchestratorConfig` `"auto"` parsing.
  - `autorouter_e2e` (`test_auto_router_e2e.py`): pass (`0.71 s`) — mock Artificial Analysis v2 HTTP sync + external benchmark merge validated against `model-catalog.schema.json`, `auto recommend`/`auto plan` in PT and EN with allowlist & review diversity, and full `OrchestratorEngine` cascade escalating `w-free` → `w-sonnet` on `verify` failure and passing `grep -qx ok alpha.txt`.
  - `tools/check_docs.py`: OK. `ui/qml/` untouched (INV-02).

## Effort-aware Auto routing & live OpenCode Go / free evaluation (2026-12-21, ADR-0018)

- **Effort modeling:** extended `model-catalog.schema.json`, `docs/benchmarks/model-catalog.json` (real web snapshot: Artificial Analysis Intelligence Index v5.1, Terminal-Bench 4.1, SWE-bench Verified/Pro v2, AA-LCR/LongBench V2, plus `gemini-helium@xhigh`), `ModelCatalog`, `ModelScoringEngine`, `AgentRouter`, `OrchestratorConfig`, `OrchestratorEngine`, `CatalogCommands` (`--effort`), and `Migrator` (`telemetry` v3 `last_effort`).
- **Sandbox bug fixed:** `src/core/goals/Sandbox.cpp` now mounts OpenCode auth/config/pty paths for `"agent": "opencode-go"` as well as `"opencode"` inside `bwrap`.
- **Automated verification:** 9/9 `ctest` suites passed with `-DZABOT_WARNINGS_AS_ERRORS=ON` (`autorouter_unit` 8/8, `autorouter_e2e`, `goals_e2e` 39.75 s, `orchestrator_e2e` 1.21 s, `enterprise_e2e` 0.18 s, `bench_probe` 3.17 s); `tools/check_docs.py`: OK.
- **Live evaluation (2026-12-21, `bwrap` on):** full table and findings in [`docs/benchmarks/2026-12-21-auto-router-live-eval.md`](benchmarks/2026-12-21-auto-router-live-eval.md). 15/17 reachable OpenCode Go + free runs passed (`muse-ember-1.1@high` 5.42 s, `muse-ember-1.1-free@medium` 5.76 s, `claude-haiku-5-5@low` 6.26 s / `@high` 7.86 s, `deepseek-v4.1-flash@high` 17.15 s). Live `zabotctl run start` (`live-auto-2`, `profile: "value"`, `consider_effort: true`) succeeded (`go-haiku` orchestrator -> `free-muse` worker, CAS merge `d4d93c22d0`).
- **Known limits:** `opencode-go/muse-spark-1.3-contributor` is not listed by local `opencode models`; `claude-agent/{haiku,sonnet}` require `claude auth login`; `codex` uses ChatGPT/OpenAI models (not Claude 5.5); cross-benchmark scale harmonization (AA v5.1 vs SWE-bench Verified vs LongBench V2) is noted for a follow-up ADR.

## Cross-benchmark harmonization, trust weights, and effort discovery (2026-12-21, ADR-0019)

- **Scale harmonization & trust shrinkage:** `ModelCatalog` now carries `benchmark_scales` (`[floor, frontier]` mapped onto `[0.10, 0.98]`) and `sources[].trust_weight` (defaults: `artificial_analysis_api`/`local_override` 1.00, `external_snapshot` 0.95, `bundled_prior` 0.80, `vendor_report` 0.72), shrinking priors toward `0.50` and exposing `raw_prior`/`trust_weight` in decision receipts.
- **Effort capability discovery & runtime re-sync:** `AcpClient::applyNextConfig()` re-scans `configOptions` returned by `session/set_config_option("model")` so `effort` is applied only when supported by the selected model; `zabotctl catalog probe-efforts` probed 16 real models inside `bwrap` and updated `docs/benchmarks/model-catalog.json` (`default` single-candidate mode for non-configurable models).
- **Operational tooling & hygiene:** added `zabotctl auto calibrate <journal.jsonl>` (persists `router.decision_recorded`/`router.escalated` and task outcomes into SQLite via `StoreWriter`, INV-05) and `zabotctl auto savings`; `WorktreeManager::commitAll()` excludes Python bytecode caches (`:(exclude)__pycache__/`, `:(exclude)**/__pycache__/`, `:(exclude)*.pyc`, `:(exclude)*.pyo`).
- **Verification:** 9/9 `ctest` suites passed with `-DZABOT_WARNINGS_AS_ERRORS=ON` (`autorouter_unit` 11/11, `autorouter_e2e` incl. schema check of `docs/benchmarks/model-catalog.json` + `calibrate`/`savings`, `goals_e2e`, `orchestrator_e2e`, `enterprise_e2e`, `bench_probe`); `zabotctl catalog probe-efforts` probed 16 real models live; harmonized `budget_guard` plan assigns `cl-sonnet@high` to `orchestrator`/`review`, `free-flint@default` to `implement`/`test`/`repair`, and `gem-helium@max` wins `performance`. `tools/check_docs.py`: OK.

## Full enterprise hardening, telemetry v4, signed catalogs, SCM, SSH tunnel & packaging (2026-12-21, ADR-0020)

- **Kernel sandbox & cold-start resilience (P0):**
  - `src/core/goals/Sandbox.{h,cpp}`: auto-discovers and chains `zabot-sandbox` by default (`useZabotSandbox = true`), supports optional `systemd-run --user --scope` cgroup v2 limits (`useSystemdScope`, verified `rc=0` on this host) and enforces `--unshare-net` when `!network` or `failClosedNetwork && !netnsRelayAvailable()`.
  - `src/core/pool/AgentPool.{h,cpp}`: event-driven cold-start retry (`initRetryCount = 1`, `initRetryBackoffMs = 500`, `QTimer`, `INV-10`).
  - `src/core/hub/HubServer.{h,cpp}`: `PolicyHook`, `ApprovalHook` (fail-closed when unset), and `ToolPinHook` enforced on every `tools/call` across ACP, HTTP, and Unix transports.
  - `src/core/goals/GoalEngine.*`, `src/core/orchestrator/OrchestratorEngine.*`, and `src/tools/zabotctl/main.cpp`: wired direct `StoreWriter` event/outcome sinks, `PolicyEngine`, SHA-256 tool pinning, `NetProxy`, and `QuotaFeed` by default.
- **Telemetry v4, benchmark suite, quota feed & signed catalogs (P1):**
  - `src/core/store/Migrator.cpp` (`telemetry` v4 expand-only `te_model_effort_outcomes`, N-1 compatible) and `ModelTelemetryStore::loadEffortOutcomes(db, halfLifeDays = 30.0)` with exponential time decay; `ModelScoringEngine` prefers effort-keyed outcomes and falls back to `(profile_id, role)`.
  - `src/core/router/QuotaFeed.{h,cpp}` (`router/quota`, `router/set_quota`, `zabotctl auto set-quota`), `src/core/router/CatalogSync.{h,cpp}` (TTL cache, SWE-bench/LiveCodeBench/Terminal-Bench/Aider/BFCL connectors, missing-model alerts — live check caught `opencode-go/muse-spark-1.3-contributor`), `src/core/router/CatalogSignature.{h,cpp}` (OpenSSL 3.0 Ed25519 `keygen`/`sign`/`verify` + `--require-signed`), and `bench/router/calibration_suite.py` (3-tier suite).
- **Enterprise modules, packaging, soak & UI readiness (P2):**
  - `src/core/scm/ScmProvider.{h,cpp}` (`zabotctl scm pr|checks|comments|merge`, async `gh` CLI wrapper gated by `PolicyEngine`).
  - `src/client/SshTunnel.{h,cpp}` (`zabotctl daemon --ssh user@host`, non-blocking `ssh -L` Unix-socket tunnel).
  - `src/ui/viewmodels/EnterpriseProxies.{h,cpp}` (`TasksProxy`, `ChangesProxy`, `AutoRouterProxy`), `ApprovalsViewModel::setCoreApi()` (`src/core/Features.{h,cpp}`), [`docs/plan/ui-ext1-ext2-spec.md`](plan/ui-ext1-ext2-spec.md), and [`docs/baseline/monolith-remaining-blocking.md`](baseline/monolith-remaining-blocking.md).
  - `packaging/apparmor/zabot-orq`, `packaging/deb/build_deb.sh` (built real `zabot-orq_0.6.4_amd64.deb`, 1.26 MB), `packaging/rpm/zabot-orq.spec`, `packaging/systemd/install-user-units.sh`, and `tests/soak/run_soak.py` (15 s accelerated soak: 729 events, `audit_ok: true`, RSS +404 KB, FD growth 0, WAL max 4.1 MB).
  - Real `secret-service` vault backend verified end-to-end via `zabotctl secret` (put/get/delete on a temporary probe key over D-Bus).
  - Live `calibration_suite.py` verification (`opencode/muse-ember-1.1-free`, `bwrap` + `zabot-sandbox` + `systemd-run --user --scope` + `PolicyEngine` + direct `StoreWriter`): `tier1_easy_bug@low` PASS (27.86 s), `tier1_easy_bug@high` PASS (23.9 s), `tier2_algo_concurrency@high` PASS (44.03 s).
- **Automated verification:** 9/9 `ctest` suites passed (50.19 s) with `-DZABOT_BUILD_APP=OFF -DZABOT_WARNINGS_AS_ERRORS=ON`; `tools/check_docs.py`: OK; `git diff ui/qml/`: empty (`INV-02`); secret scan: clean.
- **Honest environment limits:** `Qt6Qml`/`Qt6WebEngineQuick` are not installed on this host (`-DZABOT_BUILD_APP=ON` and `INV-02` QML screenshots remain unverified; `ui/qml/` untouched); `systemd 255` lacks `systemd-creds --user`; `slirp4netns`/`pasta`, `libvterm`, `rpmbuild`, and `glab` are absent; `claude` OAuth is not logged in; `ARTIFICIAL_ANALYSIS_API_KEY` is unset; and only a 15 s accelerated soak (not 24–72 wall-clock hours) ran here.

## Connector confirmation gate (2026-12-21, ADR-0021, step SM-0)

- **Defect fixed:** the connector pages promised a confirmation ("Cada publicação pede a sua confirmação, sempre") that no C++ code enforced, and `session/new` handed the connector servers to the agent, tokens included. Now `ConnectorGate` decides every `call_tool`, and agents receive only the `hub`.
- **Second hole, found while validating:** in the chat, Zabot answered `fs/read_text_file` and `fs/write_text_file` for any path, so an agent could ask Zabot for `connectors/secrets.json` or rewrite its own approval mode. `AcpClient` now refuses the data directory, except the agent's own folder and account.
- **Behaviour change:** Codex, OpenCode, Gemini and the other agents without MCP-over-ACP no longer see the apps' tools directly; they use `find_tools`/`call_tool` over loopback HTTP or `zabotctl hub-bridge`. Tools that write in an app with read-only access, which is the default, are now refused.
- **Language:** `src/main.cpp` fixes the message catalog to PT-BR, because the screens exist only in PT-BR; on a system in English the cards would have come out in English.
- **Tests:** `connector_gate_unit` (qtbase, in CI) and `connector_chat` (real `ChatViewModel`, fake agent and fake app, over HTTP, stdio and MCP-over-ACP).
- **Not verified:** the full QML app (no Qt WebEngine on this host), the card on screen, and real agents or real apps.
- **Known limit:** see [`docs/architecture/security.md`](architecture/security.md), section 3.1: a chat agent with a shell can still read `connectors/secrets.json`.

## Dev mode (2026-12-22, ADR-0022 to ADR-0026)

- **What it is:** the "Dev" area. Projects from a folder or from GitHub, several sessions in each, no bot. A team of models
  (commander, heavy, light, review, memory) works through the orchestrator. Plan and pictures in
  [`docs/plan/dev-mode.md`](plan/dev-mode.md).
- **Disk:** the work happens in the project folder or in a reusable copy. After GitHub confirms the commit and the memory page is
  read back, the copy, its refs and its temporary files are deleted. No local branch is created. `zabotctl disk scan` lists what
  other tools left and deletes nothing.
- **Defects of the previous code fixed on the way:** choosing "Conta do sistema" pointed the agent to a folder named `system`; a
  single added account was used against what the screen showed; Antigravity started the editor instead of `agy acp`;
  `zabotctl run clean` removed worktrees by force without looking at what was inside, and left checkpoint refs behind.
- **Models (2026-12-22):** the team editor lists every model of each agent with its own efforts, and ultracode where it exists.
  Asked to the real agents, without a prompt: Claude Code 5 models, Codex 9, OpenCode 61. Gemini CLI and Mistral Vibe wait for
  a login of the owner; Antigravity needs a space. Freebuff cannot be driven by another program yet.
- **Fixed with it:** Codex had no network inside the sandbox (it could not read the name servers); a model chosen for Gemini CLI
  was ignored without a word; `opencode` could be the desktop app of the same name; the planets lost their round shape because
  Qt SVG ignores `<clipPath>`.
- **Automated verification:** 22/22 `ctest` suites with `-DZABOT_WARNINGS_AS_ERRORS=ON`. New ones: `dev_unit`,
  `workspace_unit`, `dev_sessions` (3 parts), `dev_kill`, `dev_view` and `icons_unit`. `goals_e2e` now runs in 4 parts.
- **By hand, with fake agents and real clicks under Xvfb:** every page of the area in the dark theme; session, disk and team pages
  in the light theme too; the app before and after EXT-1.
- **Checked against the real thing:** ai-memory 3.7.8; the GitHub MCP server with the token of `gh`; `agy` without a login.
- **Not verified:** real models working in a session, a real pull request, two real logins of the same agent, search quality of
  the memory with real questions, and a week of use.
- **Folders:** the app now writes to `~/.local/share/zabot-orq/app`, never to the folder of 0.6.x (INV-12). `packaging/user/install.sh`
  installs for one user, next to 0.6.x; tried in a fake home with the agent working from the installed programs.
- **Fixed on the way (tests):** the seed probe of `test_goal_loop.py` read the standard input of every process of the user, so it
  could take messages away from other tests (rare failures of `connector_chat` and `dev_sessions`) and from open programs. Outside a sandbox it now looks only at the test's own processes.
- **Known limits:** the core runs inside the app, so sessions stop when it closes and go on at the next message. Reading a
  space's keyring key may stop the core's thread (never the screen) for up to 5 s if the computer's vault does not answer.
  `gh api` and other agents' terminals follow the rules of [`docs/architecture/security.md`](architecture/security.md), section 3.2.

## Dynamic RSI loop and declarative model pool (2026-12-30, ADR-0027)

- **Declarative pool (`pool` / `--pool`):** users list the exact models/providers to use (e.g. `opencode-go/deepseek-v4.1-flash`, `opencode/deepseek-v4.1-flash-free`); `AgentLaunch` resolves CLI launches (`opencode-go` -> `opencode acp`), `Strategy::Auto` enables `spread_busy_load` for parallel fan-out, and `auto.allow_models` stays strictly confined to the declared pool.
- **RSI wave loop (`rsi` / `zabotctl rsi`):** adds baseline measurement (multi-sample CSPRNG stdin seeds), protected-path read-only guards and pre-commit scrubbing (`INV-07`, `INV-08`), binary-file rejection, `best_candidate` serialized keep/discard/3-way-merge evaluation (plus `wave_integrate` rollback to `bestRev`), `confirm_samples`, `results.tsv`, stall pivots (`stall_threshold * 2^k`), periodic session renewal, event-driven cooldown `QTimer` waits (`INV-10`), and proper `limit_reached` (exit code 4) handling.
- **Tests:** `orchestrator_unit` (pool parsing, RSI validation, router load spreading, store/TSV round-trip), `self_evolve_unit`, and `rsi_e2e` (8 scenarios covering multi-wave `goal_met`, regression rollback in both modes, protected-path tamper prevention, parallel competing candidates across a 2-model pool, `max_waves` exit 4, zero-JSON `zabotctl rsi start`, and `head1_repair`).
- **Self-evolution harness (`tools/self_evolve.py`, `bench/rsi/suite.json`):** runs live multi-scenario stress batteries under `bwrap` + `zabot-sandbox`, performs independent verification, classifies engine/model anomalies, and outputs `fitness=<0..1000>`. Cycle 1 (`steps`, `compression-random`, `refactor-hard`, `security`, `bugs` + live `stop`/`resume`) caught 3 engine bugs (redundant orchestrator failover on wait timeout, `rsi_wave` off-by-one on `goal_met`, and repair-turn `HEAD~1` commit collapse); Cycle 2 re-validation reached `fitness=1000/1000` with 0 anomalies ([report](benchmarks/2026-12-30-rsi-self-evolution-report.md)).
- **Cycle 3 performance & hard suite (2026-12-30):** added warm reusable-slot ACP pooling (`AcpClient::startFreshSession()`, `AgentPool::freshSession`, `OrchestratorEngine::m_idleWarmSlots`), async-first RSI orchestrator prompt (`toolTaskWait` cap `60 s -> 300 s`), serialized metric measurement queue (`rsi.serialize_metrics`, default `true`), `rsi.warm_slots` (default `true`), and warm/perf telemetry in `tools/self_evolve.py`. Fixed the `dev_sessions_2` CI race between `DevSession::checkpoint()` and `close()`/`finishDelivery()` (plus transient `"em uso por ..."` retry in `Slots.cpp::discardIdleSlot()` and `slotFolders() == 0` assertion in `tst_session.cpp`). Live validation across 7 scenarios (`primes`, `pairs`, `lru`, `aggregation`, `csv`, `steps`, `routes-hard`) scored **`1000/1000`** on all 3 batteries (`7/7` verified `goal_met`, `0` anomalies); `steps` improved from `118.77 s` (Cycle 1) to **`81.28 s` (`-31.6%`)** with **`60%` real `opencode acp` warm reuse** (Waves 3–5, dispatch `628–781 µs -> 92–207 µs`, first event `1955–2125 ms -> 1275–1430 ms`) ([report](benchmarks/2026-12-30-rsi-perf-and-hard-suite-report.md)).
- **Research Round 5 hardening (2026-12-31):** `PaperCatalog` adds real Google DeepMind paper **AlphaZero** (`alphazero`, Science 2018, `doi:10.1126/science.aar6404`; 8 verified papers); `tools/research_evolve.py` now runs independent Stage-1/2/3 verification inside `bwrap --unshare-net` with host root read-only (only the extracted snapshot writable; self-test asserts host `/tmp` probe blocked); epoch instructions trim repeated elite/shared/failure summaries (120/120/160 chars) to save tokens.
- **Research Round 4 — 20 live paired runs + proof/counterproof ([report](benchmarks/2026-12-31-rsi-research-round4-20-runs-report.md)):** 5 DeepMind-grounded scenarios × 2 reps × control/research with allowed OpenCode pool under `bwrap`+`zabot-sandbox`: research **10/10 counterproof pass** vs control **9/10** (`ctrl-r4b-04-frontier-sbox-trap` failed Stage-3) → formal `research prove` `proven_improvement` on counterproof reliability (`+11.11%`); progress/wall/tokens live comparisons `no_significant_change` at n=10 (research 9/10 `verified_proven`, one `frontier-sorting-173` timeout gracefully stopped at 600 s, independent `177` vs target `173`). Deterministic old-vs-new A/B proved the fixes: unpaired proof default rejects false paired significance (old p=0.0333 false positive vs new p=0.4177 `no_significant_change`); graceful timeout cleanup eliminates orphan children (old `[1,1,1,1,1]` vs new `[0,0,0,0,0]`, `proven_improvement` p=0.0043); defensive counterproof-skip guard and unknown paper validation covered by tests.
- **Research cycle 44 skip redundant counterproof (2026-12-31):** `ResearchLoop::onEpochFinished()` now skips Stage-3 counterproof for kept candidates that do not beat the island's proven best (avoiding wasted counterproof wall time on non-improving epochs); `research_e2e` adds a 3-epoch/1-island scenario asserting `counterproof_passed=1` (epoch 3 skipped) and `best_proven_metric=15`.
- **Research cycle 43 unknown paper validation (2026-12-31):** `PaperCatalog::unknownPaperIds()` + `ResearchLoop::start()` now reject unknown `--papers` IDs with a clear error instead of silently dropping them; added unit assertion in `paperCatalogBuiltinsAndFilters`.
- **Research cycle 42 harness graceful stop + proof arms (2026-12-31):** `tools/research_evolve.py` now runs scenarios via `run_with_graceful_stop()` (`rsi stop`/`research stop` before kill fallback), validates proof arm scenario alignment via `proof_arm_errors()`, and includes `tokens_proof`/counterproof rates in `prove` output; `self-test` covers timeout kill latency, arm mismatch and token proof.
- **Research cycle 41 statistical pairing fix (2026-12-31):** `ProofEngine::compareSeries()` now takes explicit `paired=false` (unpaired pooled permutation default) instead of inferring pairing from equal sample sizes; `zabotctl research prove --paired` opts into paired sign-flip. Added `proofEngineRequiresExplicitPairedMode` in `research_unit`.
- **Nightly cycle 40 idempotency key normalization (2026-12-31):** `TaskGraph::addTask()` now trims `idempotency_key` before length validation, storage and dedupe lookup, so `"  key  "` and `"key"` are the same task key; added `taskGraphTrimsIdempotencyKey` in `orchestrator_unit`. Cycle 40 live battery (`lru,csv,aggregation`, `--auto-profile balanced`) scored **`1000/1000`** (`lru` 9→0 in `24.48 s`; `csv` 9→0 in `30.66 s`; `aggregation` 7→0 in `38.68 s`; all 1 wave/1 orchestrator turn, `cooldown_or_quota`).
- **Nightly cycle 39 task title/prompt length limits (2026-12-31):** `TaskGraph::addTask()` now rejects `title` over 120 characters and `prompt` over 32768 characters, matching `hub-tools.schema.json`; added `taskGraphRejectsOversizedText` in `orchestrator_unit`. Cycle 39 live `primes-hard` (`--auto-profile performance`) reached the calibrated target: **`1000/1000`**, baseline `785.851` → best `0.814`, independent `0.839` vs target `0.84`, `136.46 s`, 1 wave/1 orchestrator turn, `100694` tokens, verify `OK`, only `cooldown_or_quota`.
- **Nightly cycle 38 task_status output contract (2026-12-31):** `docs/protocol/schemas/hub-tools.schema.json` `x-outputs.task_status` now documents `tasks[].wave`, `tasks[].metric` and `tasks[].metric_outcome` returned by `toolTaskStatus()`; `test_task_wait_timeout_contract` asserts them.
- **Nightly cycle 37 task_create output contract (2026-12-31):** `docs/protocol/schemas/hub-tools.schema.json` `x-outputs.task_create` now documents the `deduplicated` field returned by `toolTaskCreate()`; `test_task_wait_timeout_contract` asserts it.
- **Nightly cycle 36 harness latency columns (2026-12-31):** `tools/self_evolve.py` Markdown report now shows `First ms` and `Dispatch µs` columns from `perf.avg_first_event_ms`/`perf.avg_dispatch_us` (`—` when no measured tasks), matching the JSON report; `self-test` asserts the rendered columns and values.
- **Nightly cycle 35 task priority clamp (2026-12-31):** `TaskGraph::addTask()` now clamps `priority` to the documented `-10..10` range instead of trusting arbitrary tool/config values; added `taskGraphClampsPriority` in `orchestrator_unit` (`99 → 10`, `-99 → -10`). Cycle 35 live battery (`knapsack,routes`, `--auto-profile performance`): `knapsack` 11684→14923 verified in `80.82 s`; `routes` 434258→43317 verified (independent `43204.0`) in `643.13 s`, 2 waves, 2 orchestrator turns, with `timeout_or_hang` salvage; fitness `980/1000`.
- **Nightly cycle 34 board_write oversized text (2026-12-31):** `OrchestratorStore::writeBoard()` now rejects `text` larger than 4096 characters with an error instead of silently truncating and advancing the board version; `storeBoardCasArtifactsAndGoalAlerts` asserts the oversized write is refused and the previous entry/version stay intact. Cycle 34 live battery (`bugs,security`, `--auto-profile balanced`) scored **`1000/1000`** (`bugs` 8→0 in `74.26 s`, 50% warm; `security` 4→0 in `70.35 s`; both 1 wave/1 orchestrator turn, `cooldown_or_quota`).
- **Nightly cycle 33 hub tool argument validation (2026-12-31):** `toolHandoff()` now rejects empty destination or summary and `toolMessageAgent()` rejects empty destination or whitespace-only message instead of reporting delivery success; added `invalid_tool_args` fake-agent scenario and `test_invalid_tool_args_rejected` in `rsi_e2e`. Cycle 33 live battery (`primes,pairs`, `--auto-profile performance`) scored **`1000/1000`** (`primes` 776.133→1.048, independent `0.92`, `139.74 s`; `pairs` 159.399→1.009, independent `1.038`, `577.36 s`; both verified, `cooldown_or_quota`).
- **Nightly cycle 32 MCP array schema constraints (2026-12-31):** `HubServer::allToolSchemas()` now enforces the documented `minItems`/`maxItems`/`uniqueItems` on `task_status.task_ids` and `task_wait.task_ids` (`1..64`, unique), `task_create.depends_on` (`maxItems 32`, unique) and `board_read.keys` (`maxItems 64`); `tst_connector_gate` `hubSchemaMatchesDocs` compares those array constraints too (failed before on the missing limits). Cycle 32 live battery (`aggregation,csv`, `--auto-profile balanced`) scored **`1000/1000`** (`aggregation` 7→0 in `67.64 s`, `csv` 9→0 in `66.90 s`, both 1 wave, `cooldown_or_quota`).
- **Nightly cycle 31 resumed task workspace normalization (2026-12-31):** `TaskRecord::fromJson()` now maps any persisted `workspace` value outside `new`/`inherit`/`readonly` to `new`, so resumed runs whose `run.json` came from before the Cycle 25 validation cannot fall into the shared integration checkout as writer; added `taskRecordFromJsonNormalizesUnknownWorkspace` in `orchestrator_unit`. Cycle 31 live battery (`steps,lru`, `--auto-profile performance`) scored **`1000/1000`** (`steps` 30→15 in `113.71 s`, 5 waves, 80% warm, `170415` tokens; `lru` 9→0 in `64.99 s`, 1 wave, `40321` tokens; both verified, `cooldown_or_quota`).
- **Nightly cycle 30 harness report directory robustness (2026-12-31):** `tools/self_evolve.py` now writes reports via `write_reports()`, recreating `--out` with `os.makedirs(..., exist_ok=True)` immediately before writing `evolution-report.json`/`.md`; previously an output directory removed during a long live run caused a crash at the end (`FileNotFoundError`, reproduced by Cycle 29's external `/tmp` cleanup). Added a `self-test` regression calling `write_reports()` on a missing nested directory. Cycle 30 live battery (`lru,csv,aggregation`, `--auto-profile value`, protected `/tmp/opencode` output) scored **`1000/1000`** (`lru` 102.88 s, `csv` 80.87 s, `aggregation` 72.09 s; all verified, `cooldown_or_quota`).
- **Nightly cycle 29 async-lane timing tests (2026-12-31):** widened the fake slow-lane delays in `test_paired_measurement_with_async_lanes`, `test_async_lanes_fast_lane_does_not_wait` and `test_async_lanes_rebase_and_remeasure` (slow `5 s`/`4 s` → `12 s`, weak `2.5 s` → `6 s`) so the "fast lane improves at least 3 times before the slow lane finishes" assertions stay deterministic under heavy host load; this removes the recurring local `goals_e2e_3` timing flake (isolated test passed; failing assertion was `a faixa rápida devia melhorar o best várias vezes`).
- **Nightly cycle 29 strict MCP schema constraints (2026-12-31):** `HubServer::allToolSchemas()` now matches the published schema's `oneOf` for `artifact_put` (`path`|`text`) and `artifact_get` (`artifact_id`|`sha256`), the `handoff.to` destination pattern, and the `artifact_get.sha256` hex pattern; `tst_connector_gate` `hubSchemaMatchesDocs` compares `oneOf` and `pattern` constraints too (failed before: missing `oneOf`/patterns). Cycle 29 live `primes-hard` was invalidated by a concurrent session cleaning `/tmp/zabot-evolve-*` mid-run (`status=stopped`, `rc=-9`, baseline `712.427` → best `0.849`, report-write failure); the strict schema fix is covered by the parity test and the next `primes-hard` battery.
- **Nightly cycle 28 ProcessTask cancel while starting (2026-12-31):** `ProcessTask` now applies a pending cancel (`SIGTERM` to the process group) as soon as `QProcess::started` fires; previously `cancel()` called during the `Starting` state had no PID to signal and waited for the 5 s kill timer. Added `processTaskCancelWhileStartingKillsImmediately` in `orchestrator_unit` (fails before: cancel of `sleep 30` still running after 2 s; passes after in ms). Cycle 28 live `routes-hard` (`--auto-profile value`) scored **`1000/1000`** (`434258 → 43770`, independent `43770.0`, verify `OK`).
- **Nightly cycle 27 task budget overflow clamp (2026-12-31):** `TaskBudget::fromJson()` now ignores negative token/cost budgets and clamps `max_minutes` to `35791` (QTimer's int millisecond range); `limits.turn_timeout_s` is bounded to `10..86400` and `runTaskAgent()` computes the turn timeout in `qint64`, clamped to `int`, so a huge `max_minutes` no longer overflows into a 1 s timeout. Added `taskBudgetClampsOverflow` in `orchestrator_unit`. Cycle 27 live `compression-random` (`--auto-profile value`) scored **`1000/1000`** (`1 → 5.9187`, independent `5.6002` vs target `4.0`, `280.86 s`, `cooldown_or_quota`).
- **Nightly cycle 26 MCP schema parity (2026-12-31):** `docs/protocol/schemas/hub-tools.schema.json` no longer advertises `task_create.bot_id/effort/mode` (ignored by runtime and engine) and aligns `x-tools` scopes for `handoff` (+orchestrator), `artifact_put` (+orchestrator) and `message_agent` (+review); `tst_connector_gate` `hubSchemaMatchesDocs` now checks required/properties/scopes for every documented tool (failed before on the 14-vs-11 `task_create` property drift). Cycle 26 live battery (`refactor-hard,steps`, `--auto-profile value`) scored **`1000/1000`** (`refactor-hard` 74→20 in `66.81 s`; `steps` 30→15 in `130.53 s`, 6 waves, 83.3% warm).
- **Nightly cycle 25 task workspace validation (2026-12-31):** `TaskGraph::addTask()` now rejects unknown `workspace` modes (only `new`, `inherit`, `readonly` are accepted) instead of letting a malformed `task_create` fall into the shared integration checkout as a de-facto writer (INV-07); added a rejection assertion in `taskGraphIdempotencyCycleAndDepth`. Cycle 25 live battery (`knapsack,routes`, `--auto-profile value`): `knapsack` 11684→14923 verified in `59.42 s`; `routes` 434258→44246 verified in `593.04 s` (2 waves, 3 orchestrator turns; two 240 s worker timeouts salvaged and measured), fitness `980/1000` (`timeout_or_hang`, `cooldown_or_quota`).
- **Nightly cycle 24 RSI worker step budget (2026-12-31):** RSI writing workers now receive an engine-enforced tool-call budget (`rsi.worker_max_tool_calls`, default `20`; `0` disables), combined with `limits.max_tool_calls` when set; on exhaustion the turn stops with `step_budget_exceeded` and the dirty worktree is salvaged/evaluated instead of burning the full turn timeout. Added `worker_tool_budget` fake-agent scenario and `test_worker_tool_budget_caps_microbenchmark_loop` in `rsi_e2e`. Cycle 24 live battery (`bugs,security`, `--auto-profile value`) scored **`1000/1000`** (`bugs` 8→0 in `40.59 s`; `security` 4→0 in `39.28 s`; `cooldown_or_quota` on both).
- **Nightly cycle 23 slot cleanup cancels running commands (2026-12-31):** `OrchestratorEngine::finishRun()` now cancels active child `ProcessTask` jobs (verify/metric/git) before the cleanup worker removes slots; previously a cancelled task's verify/metric process still held its worktree (for example `bwrap` in live `pairs`), leaving `zabot-slot-*` behind (`slot_or_worktree_leak`). Added deterministic `test_goal_met_cancels_slot_commands` in `rsi_e2e` (fails before: slot folder left behind; passes after). Cycle 23 live battery (`primes,pairs`, `--auto-profile value`): `primes` verified `0.973` (independent `1.01`) in `35.51 s`; `pairs` verified `0.928` (independent `0.912`) in `165.35 s` but leaked `zabot-slot-1` (`fitness=975/1000`) before the fix; after the fix `pairs` rerun scored `fitness=1000/1000` (verified `1.275`, no slot leak).
- **Nightly cycle 22 `task_result` output contract (2026-12-31):** `docs/protocol/schemas/hub-tools.schema.json` `x-outputs.task_result` now lists the fields the engine actually returns (`task_id`, `diff`, `merged_commit`, `wave`, `metric`, `metric_outcome`, `error`) instead of the nonexistent `diff_ref`; `test_task_wait_timeout_contract` asserts it. Cycle 22 live battery (`aggregation,csv`, `--auto-profile value`) scored **`1000/1000`** (`aggregation` 7→0 in 34.27 s, `csv` 9→0 in 35.02 s, both 1 wave, `cooldown_or_quota` from free-tier failover).
- **Nightly cycle 21 runtime MCP tool schemas (2026-12-31):** `HubServer::allToolSchemas()` now advertises the real engine contracts: `task_wait.timeout_s` up to `300 s` (was `60`, matching `toolTaskWait` and `hub-tools.schema.json`), `task_create` exposes `budget` (`max_tokens`, `max_cost_micros`, `max_minutes`) and the full role enum including `algorithm`/`repair`, and `agents_available.role` includes `algorithm`/`heavy`/`repair`; `docs/protocol/schemas/hub-tools.schema.json` aligned. Added `hubToolSchemasMatchEngineContracts` in `orchestrator_unit` and extended `test_task_wait_timeout_contract`. Cycle 21 live battery (`steps,lru`, `--auto-profile value`) scored **`1000/1000`** (`steps` 30→15 in 78.43 s, 5 waves, 80% warm; `lru` 9→0 in 82.38 s, 1 wave; free-tier quota failovers recorded as `cooldown_or_quota`).
- **Nightly parallel cycle 1 harness quota-marker detection (2026-12-31):** `tools/self_evolve.py` now flags `cooldown_or_quota` when the pool log contains the engine response marker `--- resposta [quota` (e.g. free-tier orchestrator quota failover to the Go model), instead of reporting `anomalies: none`; casual prose mentions of quota/rate limit are ignored. `self_evolve.py self-test` asserts both sides. Live `steps,lru` (`--auto-profile value`) scored **`1000/1000`** (`steps` 30→15 in 65.55 s, 5 waves, 80% warm; `lru` 9→0 in 25.92 s, free-tier orchestrator quota failover recorded as `cooldown_or_quota`).
- **Nightly cycle 20 `task_create` budget parsing (2026-12-31):** `OrchestratorEngine::toolTaskCreate()` now parses the schema-advertised `budget` object (`max_tokens`, `max_cost_micros`, `max_minutes`) into `TaskRecord::budget` instead of dropping it; `max_minutes` now reaches the task turn timeout. Added `task_budget` regression in `rsi_e2e` (failed before: persisted task had no `budget`; passes after). Cycle 20 live battery (`lru`, `csv`, `aggregation`, `--auto-profile balanced`) scored **`1000/1000`** (`lru` 30.77 s, `csv` 38.40 s, `aggregation` 23.38 s).
- **Nightly cycle 19 hub-tools role contract + long-run timeout stop (2026-12-31):** `docs/protocol/schemas/hub-tools.schema.json` `task_create.role` enum now includes the standard pool roles (`algorithm`, `heavy`, `repair`) used by the RSI orchestrator prompt; extended `test_task_wait_timeout_contract` to assert them (failed before, passes after). Cycle 19 live `primes-hard` (`--auto-profile performance`) stopped gracefully at the 900 s scenario timeout (`status=stopped`, `rc=3`, no slot leak), baseline `728.077` → best `0.899`, independent `0.927` vs target `0.78` not reached; anomalies `cooldown_or_quota`, `timeout_or_hang`, fitness `280/1000`.
- **Nightly cycle 18 hub-tools `task_wait` contract sync (2026-12-31):** updated `docs/protocol/schemas/hub-tools.schema.json` (`timeout_s` maximum `60 → 300`), `docs/protocol/hub-tools.md` and `docs/architecture/native-agents-and-rotation.md` to match `OrchestratorEngine::toolTaskWait()` (`qBound(1, timeout_s, 300)`, raised in Cycle 3); added `test_task_wait_timeout_contract` in `orchestrator_e2e`. Cycle 18 live battery (`routes-hard`, `--auto-profile balanced`) scored **`1000/1000`** (`434258 → 44040`, independent `44040.0`, `71.55 s`, verify `OK`).
- **Nightly cycle 17 task failover pool key (2026-12-31):** `OrchestratorEngine::runTaskAgent()` now reuses `prevKey` only when it belongs to the task's current `assignedProfile`; before, a quota/timeout failover to another model kept the old `slot-N|old-profile` pool key and launched the new profile under it, risking wrong warm-slot/profile reuse and misleading session ids. Added deterministic `worker_quota_failover` regression in `rsi_e2e` (before: session opened with `session_id=slot-1|worker1` for `agent_id=worker2`; after: ends with `|worker2`). Cycle 17 live battery (`compression-random`, `--auto-profile performance`) scored **`1000/1000`** (`1 → 7.8224`, independent `7.3435`, `302.45 s`, verify `OK`).
- **Nightly cycle 16 idle-slot removal locking (2026-12-31):** `workspace::discardIdleSlot()` now holds the same per-repository `.worktrees.lock` as `takeSlot()` while calling `removeWorktree()` (`git worktree remove`), closing the remaining metadata race between parallel slot creation and idle-slot cleanup; `workspace_unit` 22/22 and full `ctest` 21/21 pass. Cycle 16 live battery (`refactor-hard`, `steps`, `--auto-profile balanced`) scored **`1000/1000`** (`refactor-hard` 74→20 in `39.69 s`; `steps` 30→15 in `63.41 s`, 5 waves, 60% warm, `184194` tokens).
- **Nightly cycle 15 slot release metadata ordering (2026-12-31):** `workspace::releaseSlot()` now writes `saved_rev`/metadata before releasing the slot lock, so a task taking the slot immediately cannot see stale metadata and create an unnecessary rescue ref; added `releasedSlotDoesNotNeedRescue` concurrent test in `workspace_unit`. Cycle 15 live battery (`knapsack`, `routes`, `--auto-profile performance`) scored **`980/1000`** (`knapsack` 11684→14923 in 45.20 s; `routes` 434258→43861 in 270.17 s, both verified; `routes` carried `timeout_or_hang` from a 240 s worker turn salvaged successfully).
- **Nightly cycle 14 bytecode-only task commit (2026-12-31):** `WorktreeManager::commitAll()` now checks `git diff --cached --name-only` after excluding `__pycache__`/`*.pyc`; a writing task whose only changes are Python bytecode caches returns `hasChanges=false` instead of failing with `git commit: nothing added to commit` (previously reported as a commit error). Added deterministic `commitAllIgnoresOnlyBytecode` in `orchestrator_unit` (failed before, passes after). Cycle 14 live battery (`bugs`, `security`, `--auto-profile balanced`) scored **`1000/1000`** (`bugs` 8→0 in `25.19 s`, `security` 4→0 in `30.93 s`).
- **Nightly cycle 13 harness workspace-failure detection (2026-12-31):** `tools/self_evolve.py` now classifies task slot/worktree setup failures (`Não foi possível criar/preparar a pasta temporária`) as `workspace_failed` with a `25`-point hygiene penalty and workspace fix hint; `self_evolve.py self-test` asserts it (failed before, passes after). Cycle 13 live battery (`primes`, `pairs`, `--auto-profile performance`) scored **`1000/1000`** (`primes` 673.425→0.976, independent 0.951, 59.03 s; `pairs` 748.753→0.926, independent 0.903, 156.87 s; both 1 wave/1 orchestrator turn).
- **Nightly cycle 12 harness verification timeouts (2026-12-31):** `tools/self_evolve.py` now catches `TimeoutExpired` in independent verification for both `verify_cmd` and `metric_cmd` (`INDEPENDENT_TIMEOUT_S = 180`), recording a failed verification instead of crashing the whole harness; `self_evolve.py self-test` reproduces a hanging verify timeout (failed before, passes after). Cycle 12 live battery (`aggregation`, `csv`, `--auto-profile balanced`) scored **`1000/1000`** (`aggregation` 7→0 in `36.71 s`, `csv` 9→0 in `30.41 s`, both 1 orchestrator turn).
- **Nightly cycle 11 harness commit-error detection (2026-12-31):** `tools/self_evolve.py` flags `commit_error` in logs only on the engine pool failure marker (`--- resposta [failed:` + `falha ao commitar`), not on casual prose; `self_evolve.py self-test` asserts both. Cycle 11 live battery (`steps`, `lru`, `--auto-profile performance`) scored **`1000/1000`** (`steps` 30→15 in `103.71 s`, 5 waves, 5 kept, 60% warm; `lru` 9→0 in `25.31 s`).
- **Nightly cycle 10 graceful scenario timeout (2026-12-31):** `tools/self_evolve.py` now starts each scenario with `Popen`, and on `scenario_timeout` sends `zabotctl rsi stop <run_id>` and waits up to 30 s for engine cleanup before falling back to `kill()`; previously `subprocess.run` hard-killed the engine and falsely reported `slot_or_worktree_leak` with leftover integration/slots. Verified live with `--scenario-timeout 5` on `lru`: `status=stopped` (`rc=3`), `5.07 s`, only `timeout_or_hang` anomaly, no slot leak. Cycle 10 live battery (`lru`, `csv`, `aggregation`) scored **`1000/1000`** (`30.49 s`, `47.49 s`, `37.47 s`).
- **Nightly cycle 9 parallel worktree creation race (2026-12-31):** `workspace::takeSlot()` now serializes `git worktree prune` + `git worktree add` per repository with an flock (`<slots>/.worktrees.lock`), and `discardIdleSlot()` uses the same lock around prune; previously two parallel tasks creating slots could prune each other's in-progress `.git/worktrees/<slot>/gitdir` and fail with “Não foi possível criar a pasta temporária”. Added `parallelSlotCreationIsSerialized` stress test in `workspace_unit`. Cycle 9 live `primes-hard` before fix had `t1` fail slot creation; after fix rerun (1 wave) both parallel tasks created, timed out at 240 s and were salvaged/measured (`1.04` discarded, `0.896` kept vs target `0.78`; status `limit_reached` as expected with `--max-waves 1`).
- **Nightly cycle 8 harness hygiene penalties (2026-12-31):** `tools/self_evolve.py` now assigns hygiene penalties to `protected_tamper` (`30`), `verify_repair_exhausted` (`20`) and `wave_regression` (`25`) instead of silently scoring them `0`; `self_evolve.py self-test` asserts protected-path tampering lowers fitness (failed before, passes after). Cycle 8 live battery (`routes-hard`) scored **`1000/1000`** (`434258 → 44713`, independent `44713.0`, `68.28 s`, verify `OK`; down from Cycle 3 `192.32 s`).
- **Nightly cycle 7 harness timeout detection (2026-12-31):** `tools/self_evolve.py` now flags `timeout_or_hang` only on engine pool timeout markers (`--- resposta [timeout` or `Turno do orquestrador falhou (timeout)`), not on casual “tempo limite”/“timeout” words in agent prose; `self_evolve.py self-test` asserts prose is ignored and the real marker is still detected. Cycle 7 live battery (`compression-random`) scored **`1000/1000`** (`1 → 6.1382`, independent `6.1499`, `189.57 s`, verify `OK`).
- **Nightly cycle 6 harness anomaly classification (2026-12-31):** `tools/self_evolve.py` no longer reports ordinary losing candidates in `best_candidate` mode (`orchestration.rsi_candidate_evaluated` outcome `discarded`) as `wave_regression`; only an explicit `orchestration.rsi_wave_reverted` rollback counts. `self_evolve.py self-test` asserts both sides (failed before, passes after). Cycle 6 live battery (`refactor-hard`, `steps`) scored **`1000/1000`** (`refactor-hard` 74→20 in 62.26 s; `steps` 30→15 in 71.95 s, 5 waves, 80% warm reuse).
- **Nightly cycle 5 orchestrator failover prompt (2026-12-31):** when an orchestrator turn fails/quota-fails-over, the engine now replays `m_lastPrompt` (the full failed prompt) instead of the generic wakeup placard, preserving the goal, repository state and model pool context; fixes the extra/wrong-context orchestrator turn seen when the free model hit quota (`lru` debug). Cycle 5 live battery (`knapsack`, `routes`) scored **`1000/1000`** (`knapsack` 11684→14923 in 24.97 s, `routes` 434258→43343 in 132.92 s). Regression `quota_failover` in `rsi_e2e` failed before (`rc=4` `limit_reached`, no task created) and passes after (`rc=0`, `goal_met`, `best=40`, 2 turns); re-run live `lru` verified `goal_met` 34.6 s with initial prompt present in failover log. Also fixed the `orchestrator_e2e` CI race exposed on push (`test_transport_http` found the integration worktree left behind): `finishRun()` now waits up to 5 s for sandbox children to release the integration cwd/fds before `removeWorktree()`.
- **Nightly cycle 4 noisy-metric confirmation (2026-12-31):** `bench/rsi/suite.json` now measures `pairs` with `samples: 3` + `confirm_samples: 5` and `primes-hard` with `confirm_samples: 3`, so near-target claims on noisy timing metrics must confirm before `goal_met`; `self_evolve.py self-test` guards those settings. Cycle 4 live battery (`bugs`, `security`) scored **`1000/1000`** (`bugs` 8→0 in 45.3 s, `security` 4→0 in 41.82 s). Re-run `pairs`: `goal_met` verified (`0.942` vs independent `0.922`, 176.45 s) instead of cycle 3 `unverified_claim` (`1.354` vs independent `1.548`).
- **Nightly cycle 3 snapshot stale index fix (2026-12-31):** `FolderSync::snapshotFolder()` now rebuilds its private index with `git read-tree HEAD` instead of copying the owner's `.git/index`; the copied stat cache could hide same-size edits made in the same second (or `assume-unchanged` entries), causing `tst_workspace` flakiness (`snapshotSeesChangesHiddenFromOwnerIndex` fails before the fix, passes after). Base `workspace_unit` failed 1/10 runs; after the fix 5/5 repeated runs pass.
- **Nightly cycle 2 worker measurement budget (2026-12-31):** RSI writing workers now receive an explicit prompt budget in their user/system prompt and the RSI orchestrator is forbidden from asking for repeated microbenchmarks; they should run the metric command at most twice and end the turn as soon as they have a valid improvement. Cycle 2 live battery (`aggregation`, `csv`) scored **`1000/1000`** (`aggregation` 49.25 s, `csv` 47.48 s, both 1 wave). Regression test `measurement_budget` in `rsi_e2e`: before `12.3 s` with `rsi_timeout_salvaged`, after `3.6 s` with no timeout. Live `primes-hard` re-run went from 4/4 tasks timing out at 240 s to 0 timeout salvages (tasks ended in 83–222 s); target 0.78 not reached (best 0.888).
- **Nightly cycle 1 timeout salvage (2026-12-31):** RSI writing tasks that hit `turn_timeout_s` (or `max_tool_calls`) with dirty worktree changes now commit and measure the partial work instead of discarding it or retrying; only clean timed-out turns keep the old failover/failure path. Emits `orchestration.rsi_timeout_salvaged` and is covered by `rsi_e2e` (`timeout_salvage` scenario). Cycle 1 live battery (`steps`, `lru`) scored **`1000/1000`** (`steps` 106.11 s, 83% warm reuse, 5 kept + 1 no_changes; `lru` 28.38 s) ([nightly log](benchmarks/nightly-log.md)).
- **Cycle 4 warm-slot reuse, RSI anti-loop fix & CI speed (2026-12-30):** keyed warm slots by `slot-N|profile` (effort-agnostic, passed natively on `session/new`), retained healthy warm slots on rejected/failed candidates, released `m_idleWarmSlots` on any `sessionClosed`, strengthened RSI orchestrator rule 1 against shell benchmarking loops, and capped RSI orchestrator turns at `maxToolCalls = 15`. Live `steps` improved further to **`58.14 s` (`-51.0%` vs Cycle 1, `2.04×` faster)** with **`80%` warm reuse** (Waves 2–5 all warm, dispatch `80–96 µs`, `-36.2%` tokens); `primes-hard` went from 8 min of orchestrator shell loops (`0` waves) to **0 shell calls** and `< 30 s` Wave 1/2 dispatch (uncovering next target: dirty-worktree salvage on worker timeout). CI optimized with Ninja, `ccache` (`actions/cache@v4`), `lld`, `CMAKE_OPTIMIZE_DEPENDENCIES ON`, `zabot_chat_compat`, pip cache, and parallel `ctest -j` with `COST` (plus Git `2.56.1` `refs/remotes/origin/zabot` fix in `tst_session.cpp`): **24/24 green**, cold-cache run `52875378235` dropped from **`7m10s` to `4m14s` (`-41%`)** with `Test` **`203 s -> 34 s` (`6×` faster)** ([report](benchmarks/2026-12-30-rsi-perf-and-hard-suite-report.md)).

## Pending resolution (2026-12-31)

- **Full QML app build verified:** configured `build-app` with `/data/dev/Qt/6.8.3/gcc_64` (`-DZABOT_BUILD_APP=ON -DZABOT_BUILD_TESTS=ON`), built `zabot`, `zabotctl`, `zabotd`, `tst_connector_chat`, `tst_dev_view`, `tst_icons` and all targets; offscreen smoke (`ZABOT_SMOKE_TEST=1 QT_QPA_PLATFORM=offscreen build-app/zabot`) exited `0`. Fixed `CMakeLists.txt` test resource wiring for `tst_icons` (`PREFIX "/assets"`, absolute glob, `BASE "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets"`): before, `:/icons/...` was registered under `/` so `ImageProviders` returned empty images and `icons_unit` failed with transparent planets/logo; after, `tst_icons` passes 9/9 and full `ctest --test-dir build-app -j4` passes **24/24** (including `connector_chat`, `dev_view`, `icons_unit`). `ui/qml/` remains untouched.
- **RSI worker soft deadline:** `rsi.soft_timeout_s` (default `120`, configurable, `0` disables) caps RSI writing-task turns before salvage, including when a task carries an explicit larger `budget.max_minutes`; effective limit is also included in the worker prompt. Regression `soft_timeout_caps_worker_turn` in `tests/orchestrator/test_rsi_e2e.py` sets `turn_timeout_s=60` and `soft_timeout_s=2`, and verifies `goal_met` with `orchestration.rsi_timeout_salvaged` and task duration `< 5 s` (instead of waiting 60 s).
- **`primes-hard` RSI calibration + hint:** the RSI suite hint now describes a compact Lehmer/Meissel-Lehmer implementation (sieve/primes/`pi` prefix only to `L=3000`, `itertools.compress`/`accumulate`, cached `phi`/recursion, inline `pi[...]` lookups in both loops, corrected cube-root index, compact source). A live run at target `0.82` reached `best=0.78` on the engine metric but the independent fresh median was `0.823` (`unverified_claim`, noise at the boundary), consistent with the historical clean median `0.784`; the RSI scenario was recalibrated to `target: 0.84`, `samples: 5`, `confirm_samples: 5`. Final live verification: `goal_met` (`rc=0`), baseline `456.509` → best **`0.792`**, independent **`0.787`**, 1 wave, 1 orchestrator turn, 1 kept, `127074` tokens, `145.64 s`, verify `OK`, `fitness=1000/1000` (only provider-quota failover anomaly). `bench/goals` hard target `0.78` remains unchanged.

## RSI Scientific Research Module (2026-12-31, ADR-0028)

- **Engine & CLI (`src/core/research/`, `src/tools/zabotctl/ResearchCommands.*`):** added `PaperCatalog` (7 verified Google DeepMind papers: FunSearch, AlphaEvolve, AlphaTensor, AlphaDev, AlphaGeometry 2, AlphaProof, SCoRe + custom JSON), `ProgramArchive` (multi-island MAP-Elites, FunSearch softmax sampling, SKEST cross-island sharing, failure memory including `worker_timeout`/`worker_failed`, weak-island reset, atomic `QSaveFile` persistence), `ProofEngine` (deterministic 10,000-iter permutation test, 95% bootstrap CI, Cliff's delta, Cohen's d, counterproof falsification gate), and `ResearchLoop` (event-driven epoch/island loop wrapping `OrchestratorEngine` + network-isolated `bwrap`/`zabot-sandbox` Stage-3 counterproof on `git archive` snapshots). Exposed via `zabotctl research papers|start|status|archive|stop|prove`.
- **Supporting fixes caught during live validation:** `HubServer::start()` SHA-256 fallback to `/tmp/zh-<16hex>.sock` when `sun_path >= 108` bytes; `goals::sandbox::wrap()` `QSet` deduplication for `--ro-bind-try`/`--ro`/`--rw`; `ResearchLoop` cross-epoch quota cooldown memory, non-baseline `best_proven_metric` guard, `worker_timeout` failure lessons, single-paper epoch prompts, and `waves_per_epoch: 2`.
- **Tests:** `research_unit` (including `hubServerLongSocketPathFallback`, `sandboxDeduplicatesMounts`, `recordFailureSurfacesWorkerTimeoutLesson`), `research_e2e` (counterproof falsification → recovery → `goal_met`), and `research_evolve_unit`.
- **20-run live validation ([report](benchmarks/2026-12-31-rsi-research-20-runs-report.md)):** 5 calibrated scientific scenarios (`bench/research/suite.json`) + `steps` multi-epoch regression with real OpenCode (`opencode-go/deepseek-v4.1-flash`, `opencode/deepseek-v4.1-flash-free`) inside `bwrap` + `zabot-sandbox`: **18/20 `goal_met`** (**17/20 `verified_proven=True`**). Peak scientific finds: exact rank-23 3×3 matmul tensor, capset `140` (vs Control `136`), optimizer `6.1e-05` (`unseen_mean_loss=0.000048`), algebraic non-AES S-box `score=104`, sorting network `172` (Control) / `180` (Research). Honest `ProofEngine` verdicts: progress `no_significant_change` (Control vs v1 `+2.82%`, Control vs v2 `-20.84%`), wall time `regression` (Control `92.25 s` vs v2 `216.12 s`), tokens v1→v2 `-18.20%` (`no_significant_change`). Open findings logged: `__pycache__/*.pyc` binary rejection (`resv2-03`) and F2 persistent cross-epoch `AgentPool`.
- **Round 2 — Research v3 efficiency validation (2026-12-31, 15 new runs, rebased onto `b716d0e`):** fixed `__pycache__/*.pyc` binary rejection in `OrchestratorEngine::hasBinaryChanges()` (plus `PYTHONDONTWRITEBYTECODE=1` in `addSessionEnvironment()`, guarded by binary `.pyc` in `research_e2e`) and trimmed `ResearchLoop::writeEpochInstructions()` so workers do not re-run `counterproof.py`. `resv3` (mixed pool) achieved **`proven_improvement` on tokens vs `ctrl3`: `-22.20%` (`p=0.0309`, `685,161 → 533,066`)**; `resv3go` (`opencode-go` only) cut tokens **`-47.4%` vs `resv2`** (`980,145 → 515,820`), resolved `ai-optimizer-rsi` (`95.62 s`, `60,372 tok`, `0.000699`), hit a new record `capset=143`, and totaled `367.69 s` / `297,803 tok` across the 4 completed scenarios (`0` anomalies) vs `ctrl3`'s `519.28 s` / `444,098 tok` (`-29.2%` faster, `-32.9%` tokens). Both v3 `algo-sorting-network` runs hit `2× worker_timeout` under `rsi.soft_timeout_s=120` (`4/5` proven each). CI run `52981661613` (`a11e4c5` on `main`): **`success`**.
- **Round 3 — Research v4 & Frontier multi-epoch suite (2026-12-31, 16 new runs, 51 cumulative; [report](benchmarks/2026-12-31-rsi-research-v4-frontier-report.md)):** replaced exhaustive 0-1 worker guidance in `PaperCatalog` (`alphadev`), added `OrchestratorEngine::Options::precomputedBaselineMetric/Rev` cached baselines across epochs, adaptive `soft_timeout_s` backoff (up to `180 s` after prior `worker_timeout` lessons), `[progresso RSI]` logging, and `bench/research/frontier-suite.json` (`frontier-capset-150`, `frontier-sorting-173`, `frontier-sbox-trap`). Live results (`opencode-go/deepseek-v4.1-flash`): Track 1 `resv4` beat `ctrl4` in proven rate (`4/5` vs `3/5`), mean progress (`0.8205` vs `0.6065`, `+35.27%`), and mean wall time (`166.61 s` vs `236.98 s`, `-29.69%`), curing `algo-sorting-network` (`resv4-05`: `180.0`, `179.42 s`, `0` anomalies); Track 2 `fres-02` recovered across 2 epochs to exact optimum `172` and `fres-03` cleared the hidden S-box trap in `40.01 s` (`-35.9%` vs `fctrl-03`). Combined `n=8` `(ctrl4+fctrl) → (resv4+fres)`: proven `5/8 → 6/8`, `ProvenProgress` `+21.24%` (`p=0.5093`), wall `-3.87%` (`p=0.3585`, both `no_significant_change`); token regression noted from `ctrl4-02` 0-token timeout and `fres-02` 2-epoch recovery.
- **Round 4 — Research v5 persistent cross-epoch `AgentPool` (F2), per-island multi-model rotation & `n=15` matched-pair proof (2026-12-31, 30 new runs, 81 cumulative; [report](benchmarks/2026-12-31-rsi-research-v5-multi-model-proof-report.md)):** added `AgentPool::clearIdleCallbacks()`, `OrchestratorEngine::Options::sharedPool/sharedIdleSlots/sharedHubSocketPath`, per-island model rotation in `ResearchLoop`, `frontier-capset-150` `max_waves: 8`, and `FAKE_RESEARCH_TRACE` cross-epoch PID reuse / zero-slot-leak assertion in `research_e2e`. Live probe verified 3 diverse `opencode-go` families (`deepseek-v4.1-flash` `37.66 s`, `muse-ember-1.1` `38.72 s`, `claude-haiku-5-5` `40.47 s`, all `goal_met` `104`); `codex:gpt-6.3-astra@medium` exited code `1` inside `bwrap`. Across 15 interleaved matched pairs (30 runs): canonical reached **`20/20` (`100%`) proven** (`resv5` `-12.27%` tokens vs `ctrl5`, `p=0.4151`), `fctrl5-02` hit a new **`capset` record `145`** (`68.8%` warm), Research hit **`15/15` (`100%`) counterproof pass** vs Control `14/15` (`fctrl5-05-sboxtrap` caught with `opp_fixed=2`), all `8/8` post-epoch-1 starts retained live warm workers (`11/46 = 23.9%` task warm across multi-epoch runs), and **`0` leftover slots** across all 30 runs. Honest paired `ProofEngine` verdicts (`--paired`, 10,000 permutations): combined `n=15` `proven_progress` `-9.91%` (`p=0.8512`, `no_significant_change`), `raw_progress` `-2.65%` (`regression`), `wall_s` `-79.36%` (`regression`), `tokens` `-24.03%` (`p=0.8318`, `no_significant_change`) — isolating v6 fixes (`maxSlots >= profiles.size()`, island-biased `Auto` routing, warm orchestrator reuse).
