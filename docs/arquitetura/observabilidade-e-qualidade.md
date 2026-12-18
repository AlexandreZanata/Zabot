---
id: arq-qualidade
titulo: Observabilidade e qualidade
status: vigente
atualizado: 2026-12-18
relacionados: [INV-02, INV-03, INV-04, INV-10, INV-15, SLO-01, SLO-07]
---

# Observabilidade e qualidade

## 1. Logs

- **Categorias:** `QLoggingCategory` por módulo (`zabot.acp`, `zabot.pool`, `zabot.bus`, `zabot.router`, `zabot.orch`, `zabot.store`, `zabot.policy`, `zabot.sandbox`…).
- **Destino:**
  - sob systemd: journald (`sd_journal_send`) com os campos `ZABOT_RUN_ID`, `ZABOT_TASK_ID`, `ZABOT_AGENT`, `ZABOT_SESSION`, `ZABOT_PRINCIPAL`;
  - fora dele: `<dados>/logs/zabotd.jsonl` com rotação.
- **Protocolo ACP:** log por sessão (o parâmetro `logPath` do `AcpClient` já existe), com redação de segredos (INV-09).
- **Consulta:** `zabotctl logs --task <id>` / `--run <id>`.

## 2. Rastreamento e métricas

- **Spans:** run → tarefa → turno → chamada de ferramenta → handoff, gravados localmente (`te_*`). Exportação OTLP opcional (F3).
- **Métricas existentes no esquema:** `te_turn_metrics` (TTFT, duração, efeitos, tokens de contexto), `te_task_usage` (custo), `te_agent_history`. **Nova:** `te_handoffs` (SLO-02/04).
- **Telemetria remota:** opt-in, **desligada por padrão**, travável pela política gerenciada. Crash dumps ficam locais; quem exporta é o usuário.

## 3. Testes

| Nível | Ferramenta | Cobre | Fase |
|---|---|---|---|
| Unitário | QTest (`tests/unit/`) | Agendador, roteador (estratégias, disjuntor), motor de políticas, cron, migrações, `WorktreeManager` em repositórios temporários | F0+ |
| Contrato do protocolo | `tests/contract/protocol/` + JSON Schema | Todo método e evento do core-rpc e das ferramentas do hub; a mesma suíte roda contra `InProcessCore` e `RemoteCore` | F0 (schemas), F2 (remoto) |
| Auditoria de superfície QML | `tests/contract/qml_surface/` | Cada `Objeto.membro` usado no QML existe no `QMetaObject`; cada `required property` de delegate existe em `roleNames()` | F0 |
| ACP falso | `tests/fakes/fake-acp-agent/` | Roteiros JSONL: chunks, ferramentas, permissão, crash no meio do turno, lentidão, `loadSession` sim/não | F0 |
| Latência | `tests/perf/` com o ACP falso | SLO-01 a SLO-04 (p95 em 1.000 iterações); falha no CI se estourar | F1 |
| Sidecar falso | `tests/fakes/fake-sidecar/` (formaliza `ZABOT_TEST_SIDECAR_PROGRAM`) | Canais WhatsApp/Telegram/Discord | F0 |
| Sandbox | `tests/integration/sandbox/` | Escrita fora do worktree, leitura de `~/.ssh`, rede fora da allowlist: tudo negado | F1 |
| UI offscreen/Xvfb | Qt Quick Test + `FakeCore` (`tests/ui/`) | Páginas principais × tema escuro/claro × escala 1,0/1,25, com fontes fixas e comparação de capturas com tolerância | F0 |
| Agentes reais | Noturno, opcional | Claude Code, Codex, OpenCode e Gemini com contas de teste; os ganchos `ZABOT_TEST_*` viram casos | F1 |

Regra geral: todo teste usa `ZABOT_DATA_DIR` temporário (INV-15).

## 4. Proteção dos 140 QML (INV-02, INV-03)

1. **Auditoria de superfície:** o QML acessa diretamente 359 membros distintos dos 28 objetos de contexto (contagem de `Objeto.membro` em 2026-12-18). Acessos indiretos (ex.: um canal passado como propriedade) são cobertos pela introspecção dos tipos. Hoje um membro removido só aparece como `undefined` em tempo de execução; a auditoria transforma isso em falha de build.
2. **Avisos de QML como erro nos testes:** `ReferenceError`, `TypeError`, `Unable to assign`, laço de binding.
3. **Capturas de tela** de referência versionadas em `tests/ui/baseline/`.
4. **Bloqueio no CI:** diff em `ui/qml/**` exige o rótulo `qml-justificado` + ADR + capturas antes/depois.
5. **Opcional (F0):** registrar os objetos com `qmlRegisterSingletonInstance("Zabot", 1, 0, …)` para o `qmllint` enxergar tipos. Hoje são context properties invisíveis ao lint e o CMake usa `QT_QML_SKIP_CACHEGEN`. Só entra se a auditoria e as capturas provarem equivalência.

## 5. Saúde da thread da UI (SLO-07)

- **Em debug:** um timer de pulsação de 10 ms mede o atraso do laço de eventos; qualquer atraso acima de 50 ms vira log com pilha.
- **No CI:** grep bloqueia `QEventLoop`, `waitForFinished`, `waitForReadyRead` e `QThread::msleep` em `src/ui/`.
- **Pontos conhecidos a remover na F0:** `QEventLoop` aninhado em `src/core/Features.cpp` (linhas 433, 455, 536, 4840, 4970), `waitForFinished(10000)` (linha 1985), `QThread::msleep` (linha 7544) e o SQLite aberto na thread da UI (`src/core/Chat.cpp:519`).

## 6. CI (F0)

- **Build:** Qt 6.8.3 em cache (aqt), Release e Debug com ASan/UBSan.
- **Testes:** `ctest` com `QT_QPA_PLATFORM=offscreen`.
- **Lints:** `qmllint`, auditoria de superfície QML, validação de `docs/ai/*.yaml` e `docs/protocolo/schemas/*.json`, varredura de segredos, grep dos padrões proibidos.

| Regra | Padrões bloqueados (grep em `src/`) |
|---|---|
| INV-01 | Rotas de inferência: `/v1/messages`, `/v1/chat/completions`, `/v1/responses`, `:generateContent`, `:streamGenerateContent`; SDKs de LLM. As consultas de uso (`/api/oauth/usage`, `wham/usage`, `usage-summary`) são permitidas |
| INV-04 | `QEventLoop`, `waitForFinished`, `waitForReadyRead`, `waitForStarted`, `QThread::msleep`/`sleep` em `src/ui/` |
| INV-05 | `QSqlDatabase`, `sqlite3_open` fora de `src/core/store/` |
| ADR-0002 | Caminhos fixos `/opt/zabot/` e `.local/share/zabot` fora de `src/core/store/legacy/` |
