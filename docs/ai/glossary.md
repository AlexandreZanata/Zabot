---
id: glossary
title: Glossary (English ↔ PT-BR UI ↔ code ↔ table)
status: current
updated: 2026-12-18
---

# Glossary

Watch out for two false friends in the UI:
- **"Agentes" in the UI are bots** (personas). The native agent appears as **"provedor"** (provider).
- **"Canais" in the UI are the rooms** (`Rooms`). Messaging channels (WhatsApp/Telegram/Discord) are something else.

The **PT-BR** column is the term as the product UI shows it (the UI stays in PT-BR, ADR-0011) or, for internal concepts, its usual Portuguese name.

| Term (English) | PT-BR (UI) | Code | Table / file / event | Meaning |
|---|---|---|---|---|
| Native agent | Agente nativo | `agent` / `agent_id` (e.g. `claude-code`) | `ag_agents`, `ag_profiles` | CLI that speaks ACP (Claude Code, Codex…). The only executor of agent work (INV-01) |
| Bot | Bot (UI: "agente") | `bot` / `bot_id`, `BotsViewModel` | `bots/<id>.json`, `bt_bots` | Configured persona: instruction, appearance, native agent, model, permissions, fallbacks |
| Provider (UI) | Provedor | `provider` | `ag_agents.provider` | What the UI calls the native agent |
| Account | Conta | `account` | `ag_accounts`, `accounts/` | Login of a native agent (`CLAUDE_CONFIG_DIR`, `CODEX_HOME`…) |
| ACP | ACP | `AcpClient` | — | Agent Client Protocol v1: JSON-RPC over stdio between Zabot and the agent |
| MCP | MCP | `McpClient`, `HubServer` | — | Model Context Protocol: tools |
| MCP-over-ACP | MCP-over-ACP | `AcpClient::setAcpMcpTools` | — | MCP server with `type: "acp"` inside the ACP connection itself (no extra process) |
| Hub | Hub | `HubServer` | — | Zabot's MCP server: the only one the agent receives (ADR-0009) |
| MCP gateway | Gateway MCP | `McpGateway` | `po_tool_definitions` | User connectors kept warm in the core and exposed via `find_tools`/`call_tool` |
| Connector | Conector | `ConnectorsViewModel` | `connectors/` | External app (GitHub, Obsidian, custom MCP) |
| Topic | Tópico | `topic_id` | `bt_topics` | A bot's conversation; a task has one topic |
| Room | Sala (UI: "canal") | `RoomsViewModel`, `room_id` | `rm_rooms`, `rm_members`, `rm_entries` | Multi-agent conversation with turns, handoffs, mail and files |
| Messaging channel | Canal de mensagens | `ChannelViewModel` | `channels/<platform>.json` | WhatsApp, Telegram or Discord via a Go sidecar |
| Sidecar | Sidecar | `SidecarHost` | — | The channel's Go process; JSON-per-line protocol `{id, op, args}` |
| Routine | Rotina | `RoutinesViewModel` | `routines/<bot>.json`, `bt_routines`, `bt_runs` | Scheduled (cron etc.) or event-triggered execution |
| Project | Projeto | `DevService`, `projects/*` | `pj_projects` | Local folder, GitHub repository, or both |
| Run | Run | `RunService`, `run_id` | `or_runs` | Top-level request that produces a task graph |
| Task | Tarefa | `task_id` | `or_run_board`, `or_task_specs` | DAG node: one agent, one worktree, one principal |
| Principal | Principal | `principal_id` | `id_principals` | Identity of an agent's session in a task (token, scope, depth ≤ 3) |
| Epoch | Epoch | `boot_epoch` | `id_principals`, `or_task_specs` | Identifier of a core execution; changes on every start and marks tasks `interrupted` |
| Worktree | Worktree | `WorktreeManager` | `ws_workspaces` | The task's own git checkout |
| Dev session | Sessão | `DevSession`, `session_id` | `dv_sessions`, `dv_messages` | One window inside a project, without a bot (ADR-0022) |
| Team | Equipe | `team/set` | `dv_teams` | Who does each role: agent, space, model and effort, in order |
| Commander | Quem comanda | role `orchestrator` | `dv_teams.role` | The agent that talks to the owner and divides the work |
| Heavy work | Trabalho pesado | role `heavy` | `dv_teams.role` | Large changes, hard bugs, architecture |
| Light work | Trabalho leve | role `implement` | `dv_teams.role` | Small changes, tests, text |
| Temporary copy, slot | Cópia temporária | `workspace::Slot` | `<data>/workspaces/<repo>/zabot-slot-N` | Reusable detached checkout for a second writer (ADR-0023) |
| Write lease | Pasta em uso | `DevService` lease | `workspaces.lease_taken` | Only one session writes in the project folder at a time |
| Delivery | Entrega | `sessions/deliver` | `workspaces.delivered` | Commit, push confirmed by GitHub, pull request |
| Receipt | Recibo | `ws_receipts` | `ws_receipts` | Proof that the work is on GitHub and in the memory; nothing is deleted without it |
| Held | Retida | state `held` | `dv_sessions.state_reason` | Delivered, but the folder stays because a check failed |
| Holding area | Em espera por 7 dias | `<data>/holding` | `ws_receipts.holding_path` | Ignored files that nobody could recognize, kept before the deletion |
| Space | Espaço | `spaces/*` | `sp_spaces`, `sp_accounts` | Named group of second logins (ADR-0026) |
| This computer | Este computador | empty `space_id` | — | The normal login of each agent, without any variable |
| Project memory | Memória do projeto | `MemoryClient` | ai-memory in `<data>/memory` | One memory per project, whatever the folder, agent or account (ADR-0024) |
| Checkpoint | Checkpoint | `CheckpointService` | `ws_checkpoints` | Per-turn snapshot at `refs/zabot/run/<run>/cp/<task>/<turn>` |
| CAS merge | Merge CAS | `MergeService` | `ws_merge_ops` | `merge-tree` + `update-ref` with an expected value |
| Warm pool | Pool quente | `AgentPool` | — | Pre-started ACP sessions, ready for `session/prompt` |
| Handoff | Handoff | `HandoffComposer` | `te_handoffs` | Passing the turn between agents with a summary, next step and references |
| Rotation | Rodízio | `AgentRouter` | — | Choice of agent, account and turn by strategy (affinity, quota, latency, diversity) |
| Affinity | Afinidade | `AgentRouter` | `or_task_specs.acp_session_id` | A task keeps the same agent and account while it is alive |
| Failover / fallback | Failover / reserva ("Modelos de reserva") | `bot.fallback` | `bots/<id>.json` | Next agent/model when the current one fails or runs out of quota |
| Board | Quadro | `board_*` | `me_board` | Shared memory of the run, versioned (CAS) |
| Artifact | Artefato | `artifact_*` | `me_artifacts`, `ev_blobs` | File or text published by the run, by reference |
| Event | Evento | `EventLog` | `ev_events` | Durable fact with `seq`; written together with the projection |
| Projection | Projeção | — | `or_`, `ws_`, `rm_`… tables | Read state derived from the events |
| Managed policy | Política gerenciada | `ManagedPolicy` | `/etc/zabot-orq/policy.d/` | Administrator rules with locks |
| Sandbox | Sandbox | `zabot-sandbox` | — | Per-task isolation (Landlock, seccomp, bwrap, cgroup) |
| ClientStore | ClientStore | `ClientStore` | — | UI read cache fed by snapshot + events |
| Continuous goal | Meta contínua | `GoalEngine`, `zabotctl goal` | `goals/<run_id>/` | Autonomous loop that follows an instructions file until it reaches the goal or the owner stops it (ADR-0010) |
| Lane | Faixa | `Lane`, `graph.lanes` | `goals/<run_id>/lanes/<k>` | Parallel experiment of an iteration, with its own worktree and branch |
| Best | Melhor | `bestRef` | `zabot/goal/<run_id>/best` | Branch that only advances by CAS when a candidate beats the best and passes verify |
| Monitor | Monitor | `monitor.role` | `goals.monitor_reviewed` | Agent that reviews the run from time to time and gives guidance; it neither stops nor changes the goal |
| Protected path | Caminho protegido | `workspace.protected` | `goals.protected_reverted` | File the agents may not change (benchmark, tests); before every metric command and verification run it holds exactly the measured commit (changed files restored, untracked and ignored files removed) |
| Reason code | Código de motivo | `Lane::failKind`, `kind` | `goals.lane_failed`, `goals.candidate_discarded` | Stable English code for why a lane failed or a candidate was discarded (`verify_failed`, `not_better`, `no_changes`…); the `reason` text stays PT-BR |
| Baseline gate | Linha de base | `goal.metric.baseline` | `goals.baseline_measured` | The metric must work on the starting commit, or the run ends with `setup_failed` before any agent turn |
| Metric gaming | Exploração da métrica | prompt rule, `workspace.binary_files`, `bench/goals/` metric v3 | `best.diff` (raw, unpublished) | Improving the measurement instead of the task (import-time tables, caches across samples, embedded answers, bytecode planted where the metric imports it) |
| Benchmark scenario | Cenário de benchmark | `bench/goals/scenarios/<name>/` | `runs.jsonl`, `metric_rev` | Repository + goal + instructions used to measure agents and the engine; `hard` tightens the target |
| Extension point | Ponto de extensão | `EXT-1`, `EXT-2` | `Main.qml`, `ToolsPanel.qml` | The only edits allowed in the frozen QML |
