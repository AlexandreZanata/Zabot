---
id: arq-principios
titulo: Princípios e invariantes
status: vigente
atualizado: 2026-12-18
relacionados: [ADR-0001, ADR-0003, ADR-0004, ADR-0005, ADR-0007, ADR-0009]
---

# Princípios e invariantes

**Princípios** orientam escolhas. **Invariantes** são regras verificáveis: um PR que viola um invariante precisa de um ADR que o substitua, aprovado **antes** do código.

## Princípios

| ID | Princípio | Por quê |
|---|---|---|
| P-01 | **Agentes nativos, sempre.** O Zabot orquestra CLIs nativas via ACP e não tem loop de LLM próprio. | Os harnesses nativos evoluem mais rápido do que qualquer loop nosso e usam as contas e assinaturas do dev. |
| P-02 | **Coordenação na velocidade da memória.** Sessões quentes, entrega por push, handoffs compactos: o único tempo que sobra é o do modelo. | Orquestração multiagente só compensa se a coordenação for quase grátis. |
| P-03 | **Rodízio é política, não acaso.** Quem atende cada tarefa e cada turno sai de um roteador com afinidade, cota, latência e diversidade. | Cotas e limites por conta; revisão cruzada entre fornecedores pega mais erros. |
| P-04 | **O núcleo não depende da janela.** | Tarefas duram horas; WebEngine, GPU e QML são a parte mais instável. |
| P-05 | **Contratos QML são API pública congelada.** | Os 140 QML são o visual do produto. |
| P-06 | **Sandbox é a fronteira; permissão ACP é a experiência.** | `session/request_permission` depende de o agente cooperar. |
| P-07 | **Todo estado é evento durável, na mesma transação da projeção.** | Retomada, auditoria e multi-cliente pelo mesmo mecanismo. |
| P-08 | **Uma tarefa = um worktree + uma identidade + um orçamento.** | Isolamento de arquivos, credenciais e custo por construção. |
| P-09 | **Nativo de Linux, com degradação graciosa.** | systemd, D-Bus, Secret Service e cgroups quando existem; fallback quando não. |
| P-10 | **AI-first: documentação é contrato.** | Agentes de IA constroem este produto; docs precisas e catálogos legíveis por máquina evitam regressões. |
| P-11 | **Evolução sem big-bang.** | Cada fase entrega produto usável; a fronteira UI↔núcleo existe antes de virar processo. |

## Invariantes

| ID | Regra | Como verificar |
|---|---|---|
| INV-01 | Trabalho de agente (executar, planejar, revisar, resumir, compactar) só roda em **agentes nativos via ACP**, do catálogo em `src/core/Bots.cpp`. É proibido chamar APIs de inferência (Anthropic, OpenAI, Google…) a partir do Zabot. Consultas de uso e cota (`Usage`) não contam como trabalho de agente. | CI faz grep de endpoints de inferência e SDKs de LLM em `src/`; revisão de ADR. |
| INV-02 | Os **140 arquivos** de `ui/qml/` não mudam, exceto nos pontos **EXT-1** (`Main.qml`) e **EXT-2** (`ToolsPanel.qml`), com ADR e captura antes/depois. Telas novas são arquivos novos em `ui/qml/features/tasks/`. | CI bloqueia diff em `ui/qml/**` sem o rótulo `qml-justificado`; testes de captura. |
| INV-03 | A superfície dos **28 objetos de contexto** (propriedades, métodos, sinais, tipos de retorno) e os papéis dos modelos usados pelo QML são preservados. | Teste de auditoria de superfície (QML × `QMetaObject`), a partir da F0. |
| INV-04 | A thread da UI nunca bloqueia: sem `QEventLoop` aninhado, `waitFor*`, `sleep`, nem IO síncrono de disco ou rede. | Pulsação do laço de eventos em debug (SLO-07); grep no CI dos padrões proibidos em `src/ui/`. |
| INV-05 | Só o `StoreWriter` do núcleo escreve no SQLite. UI, sidecars e agentes nunca abrem o banco. | Grep de `sqlite3_open`/`QSqlDatabase` fora de `src/core/store/`. |
| INV-06 | Evento (`ev_events`) e projeções são gravados **na mesma transação**; o push aos clientes ocorre só após o commit. | Testes de persistência com falha injetada entre etapas. |
| INV-07 | Toda tarefa roda num **worktree próprio**, dentro do `zabot-sandbox`, como um **principal** com token de escopo. Nada roda no checkout do usuário sem regra de política explícita. | Teste de integração: o agente tenta escrever fora do worktree e é negado. |
| INV-08 | Nenhuma garantia de segurança depende só de `session/request_permission`. | Revisão de ADR; testes de sandbox com o agente em modo "aprovar tudo". |
| INV-09 | Segredos nunca ficam em texto puro em disco nem no worktree. São injetados na hora (env ou header MCP) e redigidos em logs, transcrições e eventos. | Teste de redação; varredura de segredos no CI. |
| INV-10 | O caminho agente↔agente não tem polling nem `sleep`, e não faz spawn quando há agente quente. Toda espera é orientada a evento (SLO-01 a SLO-04). | Testes de latência com o ACP falso; grep de `QTimer` de polling em `core/bus` e `core/pool`. |
| INV-11 | Esquema só muda por **migração por módulo** (`ev_migrations`), em estilo expandir/contrair, com backup antes. A versão N-1 do app continua lendo o banco. | Teste que abre o banco migrado com o binário N-1. |
| INV-12 | O diretório de dados do zabot 0.6.x (`~/.local/share/zabot`) é **somente leitura** para o produto novo; a importação usa `mode=ro`. | Teste do importador com o diretório legado montado somente leitura. |
| INV-13 | UI e documentação em PT-BR; identificadores de código, métodos, eventos e tabelas em inglês. | Revisão. |
| INV-14 | Docs e catálogos (`docs/ai/*.yaml`, `docs/protocolo/schemas/*.json`) mudam no **mesmo PR** que o comportamento. | Checklist do PR; validação de schema no CI. |
| INV-15 | Testes usam `ZABOT_DATA_DIR` temporário. Nenhum segredo, telefone, QR ou dado pessoal em fixtures, logs ou docs. | Varredura no CI; revisão. |

## Quando um invariante atrapalha

1. Não contorne. Escreva um ADR (`docs/adr/0000-modelo.md`) com contexto, alternativa e custo.
2. Se aprovado, atualize esta tabela, o `manifest.yaml` e o `AGENTS.md` no mesmo PR.
