---
id: plano-fases
titulo: Plano de construção em fases
status: vigente
atualizado: 2026-12-18
relacionados: [ADR-0001, ADR-0002, ADR-0003, ADR-0004, ADR-0005, ADR-0007, ADR-0008, ADR-0009]
---

# Plano em fases

Cada fase entrega produto usável. Critérios de aceite têm IDs `AC-Fx-nn` citados pelos ADRs. A ordem dentro da fase é a sugerida para os PRs.

## F0 — Fundação, sem mudança de comportamento

**Reaproveitar como está:** os 140 QML, `ImageProviders`, `MarkdownSupport`, `AcpClient`, o protocolo dos sidecars, o fluxo OAuth, os leitores de uso, o instalador npm de runtimes e o catálogo de agentes nativos.

**Fazer:**
1. **Identidade (ADR-0002):**
   - aplicar o identificador técnico `zabot-orq` (confirmado em 2026-12-18) nos caminhos, units e pacotes;
   - `dataDir()` e o caminho do Node vindos do manifesto;
   - `zabotctl import-legacy` somente leitura.
2. **Store (ADR-0007):** SQLite próprio com FTS5, `StoreWriter`, `EventLog`, migrações por módulo, blobs com fan-out, backup.
3. **`CoreApi` + `InProcessCore` + `ClientStore`** (ADR-0001).
4. **Extração por serviço** (playbook `extrair-servico-do-monolito`), na ordem `store` → `chat` → `rooms` → `routines` → `connectors` → `agents` → `channels` → `usage` → `terminal` → `updates` → `hub`.
5. **Migração dos JSON com tabela:** `rooms.json`, `routine-runs.json`, `local-chat.json`.
6. **Remoção dos bloqueios da UI:** `QEventLoop` aninhado, `waitForFinished`, `msleep`, SQLite na thread principal.
7. **Testes e CI:**
   - `fake-acp-agent`, `fake-sidecar`;
   - auditoria de superfície QML, capturas de referência;
   - validação dos YAML/JSON de `docs/`;
   - grep dos padrões proibidos.

| ID | Critério de aceite |
|---|---|
| AC-F0-01 | Todos os fluxos verificados em `docs/status.md` passam como testes automatizados (com `ZABOT_DATA_DIR` temporário) |
| AC-F0-02 | Nenhum ViewModel faz IO de disco, rede ou processo diretamente; tudo passa pela `CoreApi` |
| AC-F0-03 | Nenhum `QSqlDatabase`/`sqlite3_open` fora de `src/core/store/` |
| AC-F0-04 | Banco migrado é lido pelo binário N-1 |
| AC-F0-05 | `import-legacy` funciona com o diretório do 0.6.x montado somente leitura e é idempotente |
| AC-F0-06 | `git diff ui/qml/` vazio; auditoria de superfície QML e capturas verdes |
| AC-F0-07 | SLO-07: nenhuma pulsação do laço de eventos com atraso acima de 50 ms nos testes de UI |
| AC-F0-08 | `src/core/Features.cpp` deixa de existir |

## F1 — MVP do orquestrador (em processo, fronteira pronta)

**Fazer:**
1. **Agentes rápidos (ADR-0005):** `AgentPool` (implementa `Chat.warm()`), `AgentBus`, handoff compacto, `AgentRouter` (afinidade, `rodizio`, `cota`, `mais_rapido`, diversidade, disjuntor, failover usando `bot.fallback`).
2. **Gateway MCP (ADR-0009):** o agente recebe só o `hub`; conectores quentes; hash fixado; `zabot-hub-bridge` como fallback.
3. **Orquestrador:**
   - projetos, runs, tarefas e dependências; `Scheduler`; cancelamento em cascata;
   - `ResumeManager` (epoch, `interrupted`, `session/load`, prompt de continuação);
   - ferramentas `task_*`, `board_*`, `artifact_*`, `handoff`, `agents_available`.
4. **Workspace (ADR-0008):** worktree por tarefa (criação especulativa), checkpoints por turno, desfazer, merge CAS.
5. **Segurança (ADR-0003):**
   - `PolicyEngine` v1 (`po_rules`, `bot.permissions`, `AgentFolders`), aprovações persistidas;
   - `fs/*` e `terminal/*` mediados (`terminal: true`);
   - `zabot-sandbox` v1 (Landlock, seccomp, `no_new_privs`) + escopo systemd por tarefa.
6. **Integração:** `VerifyRunner` e PR draft via `gh`.
7. **UI:** reuso de `Activity`, tópicos, salas, `PermissionsPage`, `FallbackPage`, `FilesPanel`; EXT-2 (painel "Alterações") com ADR e capturas.
8. **Políticas de turno em salas:** `dono`, `rodizio`, `pipeline`, `livre`.

| ID | Critério de aceite |
|---|---|
| AC-F1-01 | Feature dividida em 3 subtarefas paralelas (Claude Code, Codex, OpenCode) em 3 worktrees → verificação → merge CAS na branch do run → PR draft |
| AC-F1-02 | `kill -9` no meio de um run → reabrir → tarefas retomadas (`session/load` ou continuação) sem filhos duplicados e sem perder checkpoints |
| AC-F1-03 | Desfazer por turno restaura exatamente o checkpoint |
| AC-F1-04 | Agente na sandbox tenta escrever em `~/.bashrc` e ler `~/.ssh/id_*` → negado e auditado |
| AC-F1-05 | Regra "sempre permitir neste projeto" vira `po_rules` e é aplicada na próxima sessão; política negada não executa mesmo com o agente em modo "aprovar tudo" |
| AC-F1-06 | No CI com `fake-acp-agent`: SLO-01 ≤ 5 ms, SLO-02 ≤ 50 ms, SLO-03 ≤ 100 ms (p95, 1.000 iterações); SLO-04 ≥ 95% num run simulado de 20 handoffs |
| AC-F1-07 | Conta marcada sem cota sai do rodízio; falha de agente aciona failover para o próximo de `bot.fallback`, com continuação |
| AC-F1-08 | Sala com política `rodizio` entre 3 agentes completa 8 handoffs, cada destino recebendo só o delta desde `read_seq` |

## F2 — v1: `zabotd`

**Fazer:**
1. **Daemon e protocolo:** `zabotd` (`RpcServer`), `RemoteCore`, protocolo core-rpc v1 com testes de contrato.
2. **systemd --user:** units, ativação por socket, `Type=notify` + watchdog, inibição de suspensão.
3. **Clientes:** multi-janela; `zabotctl` completo (tarefas, logs, backup, `audit verify`, `acp`, `mcp`).
4. **Segurança:** sandbox com bwrap + proxy de rede (allowlist); cofre (libsecret, `systemd-creds`) com migração de `connectors/secrets.json`; auditoria com cadeia de hashes.
5. **Integração:** CI (checks → tarefas de correção) e revisão automática com outro fornecedor.
6. **Operação:** atualização com drenagem, re-exec e rollback; deb + RPM com perfil AppArmor.
7. **Terminal e UI:** PTY no daemon com libvterm; `browser_*` via UI provedora; EXT-1 (área "Tarefas").

| ID | Critério de aceite |
|---|---|
| AC-F2-01 | Fechar todas as janelas → tarefas continuam; reabrir mostra o estado correto |
| AC-F2-02 | `systemctl --user restart zabotd` → a UI reconecta e retoma do último `seq` sem perder eventos |
| AC-F2-03 | Toda mensagem trocada nos testes valida contra `core-rpc.schema.json`; a suíte passa com `InProcessCore` e `RemoteCore` |
| AC-F2-04 | Atualizar o deb com 2 tarefas rodando → drenagem, reinício e retomada; rollback automático após 3 falhas de início |
| AC-F2-05 | Rede `restrita`: host fora da allowlist negado e registrado; segredos ausentes do ambiente da sandbox |
| AC-F2-06 | SLO-06: frame p99 ≤ 16 ms com 6 tarefas em streaming |
| AC-F2-07 | `zabotctl acp` usado por um editor ACP cria um run e transmite o progresso |
| AC-F2-08 | `zabotctl audit verify` detecta adulteração de um evento |

## F3 — Enterprise

**Fazer:**
- Política gerenciada com travas (`/etc/zabot-orq/policy.d`); allowlist de agentes e servidores MCP.
- Endpoints e CA corporativos; modo offline com modelos locais via agentes nativos.
- Exportação SIEM/OTLP; retenção e expurgo; orçamentos e cotas por projeto.
- Contêiner (podman rootless) como nível de isolamento opcional.
- Daemon remoto em devbox (socket via SSH); espelhos APT/RPM internos.
- Catálogos assinados de workflows e habilidades; SBOM e builds reprodutíveis.

| ID | Critério de aceite |
|---|---|
| AC-F3-01 | O administrador força rede `restrita` e lista de agentes; o usuário não consegue sobrescrever |
| AC-F3-02 | Run completo 100% offline com modelo local via agente nativo |
| AC-F3-03 | Exportação de auditoria verificável e ingerida por um coletor OTLP |
| AC-F3-04 | UI local conectada a um `zabotd` remoto via `ssh -L` com a mesma experiência |
