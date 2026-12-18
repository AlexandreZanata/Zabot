# AGENTS.md — Zabot

> **Zabot** é um orquestrador de programação enterprise para devs, nativo para Linux (C++17 / Qt 6.8.3 / QML).
> Ele **não tem cérebro próprio**: orquestra **agentes nativos** (Claude Code, Codex, Gemini CLI, OpenCode, Cursor,
> Copilot, Qwen…) via **ACP**, com **rodízio** entre eles e **interação agente↔agente em milissegundos**.
> Este arquivo é a porta de entrada para agentes de IA (Codex, OpenCode, Gemini CLI, Claude Code) e para humanos.
> Constantes (nomes, caminhos, IDs, metas) ficam em [`docs/ai/manifest.yaml`](docs/ai/manifest.yaml).

## 1. Leia primeiro (roteamento de contexto)

Carregue só o que a tarefa pede. Sempre: este arquivo + `docs/ai/manifest.yaml` + [`docs/arquitetura/principios-e-invariantes.md`](docs/arquitetura/principios-e-invariantes.md).

| Se a tarefa envolve… | Leia também |
|---|---|
| Onde um código está hoje / para onde vai | [`docs/ai/modulos.yaml`](docs/ai/modulos.yaml) |
| Agentes, sessões ACP, pool quente, rodízio, latência | [`docs/arquitetura/agentes-nativos-e-rotatividade.md`](docs/arquitetura/agentes-nativos-e-rotatividade.md), ADR-0004, ADR-0005, ADR-0009 |
| Runs, tarefas, worktrees, merge, PR/CI | [`docs/arquitetura/orquestrador.md`](docs/arquitetura/orquestrador.md), ADR-0008 |
| UI, QML, ViewModels | [`docs/arquitetura/ui-e-contratos-qml.md`](docs/arquitetura/ui-e-contratos-qml.md), playbook [`adicionar-membro-viewmodel`](docs/ai/playbooks/adicionar-membro-viewmodel.md) |
| Protocolo UI↔núcleo | [`docs/protocolo/core-rpc.md`](docs/protocolo/core-rpc.md), [`core-rpc.schema.json`](docs/protocolo/schemas/core-rpc.schema.json) |
| Ferramentas do hub (MCP) | [`docs/protocolo/hub-tools.md`](docs/protocolo/hub-tools.md), [`hub-tools.schema.json`](docs/protocolo/schemas/hub-tools.schema.json), playbook [`adicionar-ferramenta-hub`](docs/ai/playbooks/adicionar-ferramenta-hub.md) |
| Banco, migrações, eventos, blobs | [`docs/arquitetura/persistencia.md`](docs/arquitetura/persistencia.md), [`docs/ai/eventos.yaml`](docs/ai/eventos.yaml), playbook [`adicionar-migracao`](docs/ai/playbooks/adicionar-migracao.md) |
| Sandbox, políticas, segredos, auditoria | [`docs/arquitetura/seguranca.md`](docs/arquitetura/seguranca.md), ADR-0003 |
| systemd, empacotamento, atualização | [`docs/arquitetura/linux-e-distribuicao.md`](docs/arquitetura/linux-e-distribuicao.md) |
| Testes, logs, métricas, regressão de QML | [`docs/arquitetura/observabilidade-e-qualidade.md`](docs/arquitetura/observabilidade-e-qualidade.md) |
| Planejar trabalho, critérios de aceite | [`docs/plano/fases.md`](docs/plano/fases.md), [`docs/plano/riscos-e-alternativas.md`](docs/plano/riscos-e-alternativas.md) |
| Refatorar o monólito (Fase 0) | playbook [`extrair-servico-do-monolito`](docs/ai/playbooks/extrair-servico-do-monolito.md) |
| Novo agente nativo no catálogo | playbook [`adicionar-agente-nativo`](docs/ai/playbooks/adicionar-agente-nativo.md) |
| O que já existe e foi verificado | [`docs/baseline/estado-atual.md`](docs/baseline/estado-atual.md), [`docs/status.md`](docs/status.md) |
| Termos (PT ↔ código ↔ tabela) | [`docs/ai/glossario.md`](docs/ai/glossario.md) |

## 2. Regras invioláveis (resumo)

Texto completo e forma de verificação em `principios-e-invariantes.md`. Violar um invariante exige um ADR novo **antes** do código.

- **INV-01** Trabalho de agente só em **agentes nativos via ACP**. Nada de chamar APIs de modelo para executar, planejar ou resumir.
- **INV-02** Os **140 QML/JS** em `ui/qml/` estão congelados. Só os pontos de extensão EXT-1/EXT-2, com ADR e captura antes/depois.
- **INV-03** A superfície dos **28 objetos de contexto** (nomes, tipos, assinaturas, sinais, papéis de modelo) é preservada.
- **INV-04** A thread da UI nunca bloqueia: sem `QEventLoop` aninhado, `waitFor*`, `sleep`, nem IO síncrono de disco/rede.
- **INV-05** Só o `StoreWriter` do núcleo escreve no SQLite. UI, sidecars e agentes nunca abrem o banco.
- **INV-06** Evento e projeção vão na mesma transação; o push aos clientes só acontece depois do commit.
- **INV-07** Toda tarefa tem worktree próprio, `zabot-sandbox` e principal com token.
- **INV-08** Nenhuma garantia de segurança depende só de `session/request_permission`.
- **INV-09** Segredos nunca ficam em texto puro em disco nem no worktree, e são redigidos em logs e eventos.
- **INV-10** O caminho agente↔agente não tem polling nem spawn quando há agente quente; toda espera é orientada a evento.
- **INV-11** Esquema muda só por migração por módulo (expandir/contrair), com backup prévio; a versão N-1 lê o banco.
- **INV-12** O diretório de dados do zabot 0.6.x (`~/.local/share/zabot`) é **somente leitura** para o produto novo.
- **INV-13** UI e docs em PT-BR; identificadores de código, métodos, eventos e tabelas em inglês.
- **INV-14** Docs e catálogos (`modulos.yaml`, `eventos.yaml`, schemas) mudam no **mesmo PR** que o comportamento.
- **INV-15** Testes usam `ZABOT_DATA_DIR` temporário; nenhum segredo ou dado pessoal em fixtures, logs ou docs.

## 3. Estado atual × alvo

- **Hoje (baseline, [existe]):** um executável `zabot` monolítico. [`src/main.cpp`](src/main.cpp) cria e liga 28 objetos de contexto. [`src/core/Features.cpp`](src/core/Features.cpp) (~7,7 mil linhas) e [`src/core/Chat.cpp`](src/core/Chat.cpp) (~3,5 mil) misturam domínio, IO e UI. Detalhes em `docs/baseline/estado-atual.md`.
- **Alvo:** `zabotd` (núcleo sob systemd --user), `zabot` (UI fina), `zabotctl` (CLI e ponte ACP/MCP) e os helpers `zabot-sandbox` e `zabot-hub-bridge`. Visão em [`docs/arquitetura/visao-geral.md`](docs/arquitetura/visao-geral.md).
- **Caminho:** F0 fundação → F1 MVP do orquestrador → F2 v1 com `zabotd` → F3 enterprise ([`docs/plano/fases.md`](docs/plano/fases.md)).
- Caminhos marcados **[planejado: Fx]** em `docs/ai/modulos.yaml` ainda não existem. Não os referencie no código antes da fase.

## 4. Mapa rápido do código atual

| Arquivo | Conteúdo | Destino (alvo) |
|---|---|---|
| `src/main.cpp` | Cria e liga os 28 objetos, carrega o QML, ganchos `ZABOT_TEST_*` | `src/ui/main.cpp` + `src/daemon/main.cpp` |
| `src/core/AcpClient.*` | Cliente ACP v1 (JSON-RPC stdio) e servidor MCP-over-ACP | `src/core/acp/` |
| `src/core/Chat.*` | `MessagesModel`, `ChatViewModel` (sessões, hub, MCP, persistência), `TerminalView` | `ui/viewmodels`, `core/{pool,bus,hub,connectors,chat}`, `ui/render` |
| `src/core/Features.*` | 16 ViewModels (Connectors … Channels) | Um módulo por domínio em `src/core/` |
| `src/core/Bots.*` | Catálogo dos 15 agentes nativos + bots (`bots/<id>.json`) | `core/agents` + `ui/viewmodels` |
| `src/core/AppItems.*` | App, Ui, Background, Updates, Attention, AgentFolders, Actions | Maioria na UI; `core/updates`, `core/policy` |
| `src/core/ImageProviders.*`, `MarkdownSupport.*` | Renderização | `src/ui/render/` |
| `ui/qml/` | 140 QML/JS (congelados) | Inalterado |
| `ui/qmltypes/zabot_ui_qt.qmltypes` | Contrato do módulo QML `Zabot` | Inalterado |

## 5. Build, execução e testes

```bash
cmake -S . -B build -DCMAKE_PREFIX_PATH=/caminho/para/Qt/6.8.3/gcc_64 -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ZABOT_DATA_DIR="$(mktemp -d)" ZABOT_SMOKE_TEST=1 QT_QPA_PLATFORM=offscreen ./build/zabot
```

- Ainda **não há suíte automatizada**; ela chega na F0 em `tests/`. Até lá use os ganchos `ZABOT_TEST_PROMPT`, `ZABOT_TEST_AUTOAPPROVE`, `ZABOT_TEST_ANSWER_CARD`, `ZABOT_TEST_QUIT_MS`, `ZABOT_TEST_SIDECAR_PROGRAM`, `ZABOT_TEST_UPDATE_*`, `ZABOT_TEST_LINK_WHATSAPP` (veja `src/main.cpp`).
- **Sempre** use `ZABOT_DATA_DIR` temporário em testes (INV-15).

## 6. Como trabalhar aqui

1. Localize a fase (`docs/plano/fases.md`) e o módulo (`docs/ai/modulos.yaml`).
2. Se a mudança contraria um ADR ou invariante, **pare** e proponha um ADR com [`docs/adr/0000-modelo.md`](docs/adr/0000-modelo.md).
3. Siga o playbook correspondente em `docs/ai/playbooks/`.
4. Testes no mesmo PR: ACP falso para fluxos de agente, auditoria de superfície QML, capturas de tela.
5. Atualize docs e catálogos no mesmo PR (INV-14).
6. Uma branch por tarefa e commits convencionais em PT-BR (`feat:`, `fix:`, `refactor:`, `test:`, `docs:`, `chore:`).

## 7. Definição de pronto

- [ ] Build Release sem avisos novos; teste de fumaça offscreen passa.
- [ ] Nenhum diff em `ui/qml/`, ou ADR + capturas antes/depois para EXT-1/EXT-2.
- [ ] Auditoria de superfície QML e testes de contrato passam (a partir da F0).
- [ ] Fluxos de agente cobertos com o ACP falso; metas SLO de latência dentro do orçamento (a partir da F1).
- [ ] Thread da UI sem bloqueios (INV-04).
- [ ] Docs, `modulos.yaml`, `eventos.yaml` e schemas atualizados.
- [ ] Nenhum segredo, token, telefone, QR ou dado de conta no diff.

## 8. Convenções

- **IDs estáveis:** `INV-nn`, `P-nn`, `ADR-nnnn`, `F0–F3`, `AC-Fx-nn`, `R-nn`, `SLO-nn`, `EXT-n`. Nunca renumere; marque como obsoleto.
- **Marcadores de estado:** **[existe]**, **[planejado: Fx]**, **[proposto]**.
- **Datas absolutas** (AAAA-MM-DD).
- **Nomes:** classes em CamelCase; tabelas e eventos em `snake_case` com prefixo de módulo (`or_`, `ws_`, `po_`, `ev_`…); eventos no formato `modulo.algo_no_passado`.

## 9. Não faça

- Não chame APIs de LLM diretamente para trabalho de agente (INV-01).
- Não "melhore" o visual editando os 140 QML (INV-02).
- Não abra o SQLite fora da camada de persistência do núcleo (INV-05).
- Não use `QEventLoop` aninhado, `waitForFinished` ou `QThread::msleep` na thread principal (INV-04).
- Não adicione polling nem `sleep` no caminho entre agentes (INV-10).
- Não leia nem escreva `~/.local/share/zabot` em testes (INV-12, INV-15).
- Não commite segredos, telefones, QR, `connectors/secrets.json` nem dumps de banco.
