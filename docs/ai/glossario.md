---
id: glossario
titulo: Glossário (PT ↔ código ↔ tabela)
status: vigente
atualizado: 2026-12-18
---

# Glossário

Atenção a dois falsos amigos da UI:
- **"Agentes" na UI são bots** (personas). O agente nativo aparece como **"provedor"**.
- **"Canais" na UI são as salas** (`Rooms`). Canais de mensagens (WhatsApp/Telegram/Discord) são outra coisa.

| Termo | No código | Tabela / arquivo | Significado |
|---|---|---|---|
| Agente nativo | `agent` / `agent_id` (ex.: `claude-code`) | `ag_agents`, `ag_profiles` | CLI que fala ACP (Claude Code, Codex…). Único executor de trabalho de agente (INV-01) |
| Bot (UI: "agente") | `bot` / `bot_id`, `BotsViewModel` | `bots/<id>.json`, `bt_bots` | Persona configurada: instrução, aparência, agente nativo, modelo, permissões, reservas |
| Provedor (UI) | `provider` | `ag_agents.provider` | Como a UI chama o agente nativo |
| Conta | `account` | `ag_accounts`, `accounts/` | Login de um agente nativo (`CLAUDE_CONFIG_DIR`, `CODEX_HOME`…) |
| ACP | `AcpClient` | — | Agent Client Protocol v1: JSON-RPC em stdio entre o Zabot e o agente |
| MCP | `McpClient`, `HubServer` | — | Model Context Protocol: ferramentas |
| MCP-over-ACP | `AcpClient::setAcpMcpTools` | — | Servidor MCP `type: "acp"` dentro da própria conexão ACP (sem processo extra) |
| Hub | `HubServer` | — | Servidor MCP do Zabot: único que o agente recebe (ADR-0009) |
| Gateway MCP | `McpGateway` | `po_tool_definitions` | Conectores do usuário mantidos quentes no núcleo e expostos via `find_tools`/`call_tool` |
| Conector | `ConnectorsViewModel` | `connectors/` | App externo (GitHub, Obsidian, MCP personalizado) |
| Tópico | `topic_id` | `bt_topics` | Conversa de um bot; uma tarefa tem um tópico |
| Sala (UI: "canal") | `RoomsViewModel`, `room_id` | `rm_rooms`, `rm_members`, `rm_entries` | Conversa multiagente com turno, handoffs, mail e arquivos |
| Canal de mensagens | `ChannelViewModel` | `channels/<plataforma>.json` | WhatsApp, Telegram ou Discord via sidecar Go |
| Sidecar | `SidecarHost` | — | Processo Go do canal; protocolo JSON por linha `{id, op, args}` |
| Rotina | `RoutinesViewModel` | `routines/<bot>.json`, `bt_routines`, `bt_runs` | Execução agendada (cron etc.) ou por evento |
| Projeto | `ProjectService` | `pj_projects` | Repositório git com `.zabot/project.toml` |
| Run | `RunService`, `run_id` | `or_runs` | Pedido de nível superior que gera um grafo de tarefas |
| Tarefa | `task_id` | `or_run_board`, `or_task_specs` | Nó do DAG: um agente, um worktree, um principal |
| Principal | `principal_id` | `id_principals` | Identidade da sessão de um agente numa tarefa (token, escopo, profundidade ≤ 3) |
| Epoch | `boot_epoch` | `id_principals`, `or_task_specs` | Identificador da execução do núcleo; muda a cada início e marca tarefas `interrupted` |
| Worktree | `WorktreeManager` | `ws_workspaces` | Checkout git próprio da tarefa |
| Checkpoint | `CheckpointService` | `ws_checkpoints` | Snapshot por turno em `refs/zabot/cp/<tarefa>/<turno>` |
| Merge CAS | `MergeService` | `ws_merge_ops` | `merge-tree` + `update-ref` com valor esperado |
| Pool quente | `AgentPool` | — | Sessões ACP pré-iniciadas, prontas para `session/prompt` |
| Handoff | `HandoffComposer` | `te_handoffs` | Passagem de vez entre agentes com resumo, próximo passo e referências |
| Rodízio | `AgentRouter` | — | Escolha de agente, conta e turno por estratégia (afinidade, cota, latência, diversidade) |
| Afinidade | `AgentRouter` | `or_task_specs.acp_session_id` | Tarefa mantém o mesmo agente e conta enquanto viva |
| Failover / reserva | `bot.fallback` | `bots/<id>.json` | Próximo agente/modelo quando o atual falha ou estoura cota ("Modelos de reserva") |
| Quadro | `board_*` | `me_board` | Memória compartilhada do run, com versão (CAS) |
| Artefato | `artifact_*` | `me_artifacts`, `ev_blobs` | Arquivo ou texto publicado pelo run, por referência |
| Evento | `EventLog` | `ev_events` | Fato durável com `seq`; gravado junto da projeção |
| Projeção | — | tabelas `or_`, `ws_`, `rm_`… | Estado de leitura derivado dos eventos |
| Política gerenciada | `ManagedPolicy` | `/etc/zabot-orq/policy.d/` | Regras do administrador com travas |
| Sandbox | `zabot-sandbox` | — | Isolamento por tarefa (Landlock, seccomp, bwrap, cgroup) |
| ClientStore | `ClientStore` | — | Cache de leitura da UI alimentado por snapshot + eventos |
| Ponto de extensão | `EXT-1`, `EXT-2` | `Main.qml`, `ToolsPanel.qml` | Únicas edições permitidas no QML congelado |
