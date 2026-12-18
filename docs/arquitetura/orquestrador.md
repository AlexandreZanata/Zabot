---
id: arq-orquestrador
titulo: Modelo do orquestrador
status: vigente
atualizado: 2026-12-18
relacionados: [ADR-0005, ADR-0008, arq-agentes-nativos, arq-persistencia]
---

# Modelo do orquestrador

O orquestrador é **determinístico**: fila, grafo de tarefas, worktrees, merge e políticas são código. Decompor, implementar e revisar é trabalho dos **agentes nativos** (INV-01). O modelo de dados já existe em grande parte no esquema do `zabot.db` (`or_*`, `ws_*`, `id_*`, `po_*`, `ex_*`, `me_*`); a reconstrução atual ainda não o usa.

## 1. Entidades

| Entidade | Tabela | Estado | Notas |
|---|---|---|---|
| Projeto | `pj_projects` | planejado: F1 | Raiz git, remoto, branch padrão, `.zabot/project.toml`. Detectado pela pasta de trabalho do bot. |
| Run | `or_runs` | planejado: F1 | Pedido de nível superior. Origem: `chat`, `routine`, `ci`, `channel`, `cli`, `acp` ou `room`. Tem orçamento e `correlation_id`. Pode ter uma sala associada. |
| Tarefa | `or_run_board` (existe) + `or_task_specs`, `or_task_deps` | planejado: F1 | Nó do DAG: prompt, papel, agente/modelo/modo, workspace, verificação, tentativas, prioridade, orçamento. |
| Principal | `id_principals` (existe) | F1 | Identidade da sessão do agente na tarefa: token, escopo, `depth ≤ 3`, `boot_epoch`, revogação. |
| Workspace | `ws_workspaces`, `ws_checkpoints`, `ws_merge_ops` (existem) | F1 | Um worktree por tarefa. |
| Sessão e turnos | `ex_transcript`, `ex_snapshots`, `ex_effects`, `te_turn_metrics` (existem) | F1 | Transcrição ACP, efeitos intencionados e métricas. |
| Memória do run | `me_board`, `me_artifacts`, `me_results` (existem, FTS5) | F1 | Quadro e artefatos compartilhados entre os agentes do run. |
| Idempotência | `or_idempotency` (existe) | F1 | `task_create` repetido após retomada não duplica filhos. |

## 2. Ciclo de vida da tarefa

`status` segue o CHECK existente de `or_run_board`. `queued`, `running`, `waiting_children` e `integrating` são valores de `substatus` dentro de `working`.

```mermaid
stateDiagram-v2
  [*] --> queued: task_create / modelo de workflow
  queued --> running: dependências ok + vaga no agendador
  running --> input_required: ask_user / aprovação pendente
  input_required --> running: resposta do dono
  running --> waiting_children: delegou subtarefas
  waiting_children --> running: filhos concluídos
  running --> integrating: turno final concluído
  integrating --> completed: verificação ok + merge CAS ok
  integrating --> running: teste falhou (laço de correção, máx. N)
  integrating --> input_required: conflito / review humano
  running --> interrupted: zabotd reiniciou (epoch mudou)
  interrupted --> queued: retomar
  running --> cancelled: cancelamento em cascata
  running --> failed: erro / orçamento esgotado
```

## 3. Delegação entre agentes

- **Quem decompõe:** a persona "Orquestrador", um bot nativo em modo plano com workspace somente leitura, cujo único poder de escrita são as ferramentas `task_*` do hub.
- **Modelos de workflow:** `.zabot/workflows/*.toml` para fluxos repetíveis (ex.: planejar → implementar N em paralelo → verificar → revisar com outro fornecedor → integrar → PR).
- **Ferramentas:** contrato em [hub-tools](../protocolo/hub-tools.md). As principais são `task_create`, `task_wait`, `task_result`, `task_cancel`, `board_*`, `artifact_*`, `message_agent` e `handoff`.
- **Limites:**
  - profundidade máxima de 3 (`id_principals.depth`);
  - o orçamento do filho não passa do que resta ao pai;
  - `idempotency_key` obrigatória em `task_create`.
- **Entre fornecedores:** um pai Claude Code pode delegar a um filho Codex. O roteador escolhe o agente (veja [rodízio](agentes-nativos-e-rotatividade.md#7-agentrouter-rodízio-planejado-f1)).

## 4. Agendador

- **Fila de prontos:** tarefas com dependências satisfeitas, ordenadas por prioridade e depois pela idade do run.
- **Vagas:**
  - global, padrão `min(núcleos/2, 4)`;
  - por conta/fornecedor, conforme as janelas do `Usage`;
  - por projeto (máximo de worktrees);
  - pressão de memória (PSI).
- **Despacho rápido:** quando uma dependência fica pronta, o agente da tarefa já está quente (pré-aquecido no planejamento). O despacho é um `session/prompt` (SLO-03).
- **Prioridade de CPU:** tarefas em primeiro plano (o usuário está olhando) recebem `CPUWeight` maior no `zabot-tasks.slice`.
- **Cancelamento em cascata:** `session/cancel` → 10 s de carência → `SIGTERM` no grupo → parada do escopo systemd (mata a árvore inteira pelo cgroup) → `cancelled`. O worktree fica preservado até o TTL de limpeza.

## 5. Retomada após restart

1. Ao subir, o `zabotd` gera um novo `boot_epoch`. Tarefas `working` de epoch anterior viram `interrupted`; `ex_effects` em `intended` viram `unknown` para reconciliação.
2. O `ResumeManager` decide por tarefa (`auto_resume`):
   - se o agente anuncia `loadSession` e o worktree bate com o último checkpoint → `session/load`;
   - senão, sessão nova com **prompt de continuação**: resumo de `ex_transcript`, `git diff base..HEAD`, último plano e pendências.
3. Worktree sujo → checkpoint antes de retomar.
4. `or_idempotency` evita duplicar filhos quando o agente repete `task_create`.

## 6. Worktrees, checkpoints e merge (ADR-0008)

- **Criação:** `git worktree add -b zabot/<run>/<slug> <dados>/workspaces/<projeto>/<tarefa> <base_ref>`, registrada em `ws_workspaces`. É especulativa: acontece quando a tarefa é planejada, não quando é despachada.
- **Checkpoint por turno, sem tocar no índice do usuário:** `GIT_INDEX_FILE` temporário → `git add -A` → `write-tree` → `commit-tree` → ref `refs/zabot/cp/<tarefa>/<turno>` (`ws_checkpoints`). Permite desfazer por turno.
- **Integração filho → branch do pai** com CAS:
  1. `git merge-tree --write-tree` (git ≥ 2.38) calcula o merge sem worktree;
  2. se limpo, `git update-ref <ref> <novo> <esperado>` (`ws_merge_ops.expected_target_rev`);
  3. conflito → tarefa de resolução ou `input_required`.
- **Hooks:** operações internas rodam com `-c core.hooksPath=/dev/null`. Hooks do repositório só rodam dentro da sandbox, se a política permitir.
- **Disco:** caches de toolchain compartilhados (pnpm, npm, cargo, maven) e, em btrfs/XFS, cópia reflink de `node_modules`/`target` do checkout principal.
- **Limpeza:** `git worktree prune` e liberação (`released`) após o TTL; `pruned_at_ms` registra.

## 7. Verificação, revisão, PR e CI

| Etapa | Como | Estado |
|---|---|---|
| Verificação | `VerifyRunner` executa `[verify]` do `.zabot/project.toml` na sandbox, sem segredos; lê JUnit quando existir; falhas voltam ao agente num laço limitado (N=3) | F1 |
| Revisão automática | Tarefa de revisão com **outro fornecedor**; achados locais; publica no PR se a política permitir | F2 |
| Revisão humana | Comentários do PR viram tarefas | F2 |
| PR | `git push` pelo `zabotd`, fora da sandbox e após a política (`git.push` é "perguntar" por padrão); depois `gh pr create --draft` (GitLab: `glab` ou REST) | F1 (draft) |
| CI | Polling com backoff (`gh pr checks`, `gh run view --log-failed`); falha gera `scm.check_failed`, que dispara rotina por evento e cria a tarefa de correção | F2 |

Exemplo de `.zabot/project.toml`:

```toml
[verify]
setup  = ["pnpm install --frozen-lockfile"]
checks = [
  { name = "lint", run = "pnpm lint" },
  { name = "test", run = "pnpm test -- --run" },
]

[sandbox]
rede = "restrita"
permitir_hosts = ["registry.npmjs.org", "github.com"]
```

## 8. O que vem do ACP e do MCP

| Necessidade | Mecanismo | Estado hoje |
|---|---|---|
| Sessão no worktree; retomada | `session/new` (cwd = worktree), `session/load` | Existe; `load` varia por agente |
| Planejar → executar | `session/set_mode`, atualizações `plan` | Existe (`AcpClient::planUpdated`); falta UI de plano por tarefa |
| Aprovação | `session/request_permission` → `PolicyEngine` | Existe; regras são stub |
| Arquivos mediados | `fs/read_text_file`, `fs/write_text_file` com checagem de caminho | Existe, sem política |
| Comandos mediados | `terminal/create`, `output`, `wait_for_exit`, `kill`, `release` no PTY da sandbox | **Falta** (`terminal: false` em `src/core/AcpClient.cpp:74`) |
| Ferramentas do hub | MCP-over-ACP; fallback `zabot-hub-bridge` | Só MCP-over-ACP |
| Conectores | Gateway MCP + `call_tool` com hash fixado | Existe, sem fixação de hash |
| Zabot como agente para editores | `zabotctl acp` (Zed, JetBrains, Neovim) | F2 |

## 9. Onde aparece na UI atual

| Conceito | Contrato existente | Muda QML? |
|---|---|---|
| Run | Sala (`Rooms` → `ChannelPage`): membros = agentes; handoffs, mail e arquivos já existem | Não |
| Tarefa | Tópico do bot responsável (`Chat.topics`, `TopicTab`, `Chat.activeSessions`) | Não |
| Painel de execução | `Activity.items` (`kind="topic"`, `waiting` = `input_required`, `stopTopic` = cancelar) | Não |
| Regras | `bot.permissions` (`PermissionsPage`) + `Approvals` | Não |
| Worktree | `FilesPanel` e `TerminalPanel` com cwd no worktree | Não |
| Failover | `bot.fallback` (`FallbackPage`, "Modelos de reserva") | Não |
| Diff, checkpoints, desfazer | `ui/qml/features/tasks/DiffPanel.qml` | EXT-2 (F1) |
| Grafo de tarefas, PR/CI | `ui/qml/features/tasks/TasksPage.qml` | EXT-1 (F2) |
