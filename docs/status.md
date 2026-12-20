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
  - build of the full app after the additive change to `AcpClient` (`setFsRoots`, `setStrictModel`, `exited` signal): the Qt modules beyond qtbase are missing;
  - runs with the other ACP CLIs (Claude Code, Codex, Gemini CLI);
  - runs longer than one hour (the longest soak was 45 minutes).
