---
id: hub-tools
titulo: Ferramentas do hub (MCP) expostas aos agentes
status: vigente
atualizado: 2026-12-18
relacionados: [ADR-0005, ADR-0009, arq-agentes-nativos, arq-orquestrador]
schema: docs/protocolo/schemas/hub-tools.schema.json
---

# Ferramentas do hub

O `hub` é o **único** servidor MCP que um agente nativo recebe (ADR-0009). Ele chega por MCP-over-ACP (`type: "acp"`, já implementado em `AcpClient::setAcpMcpTools`) ou, como fallback, pelo `zabot-hub-bridge` (stdio → `hub.sock` com o token do principal).

- **Fonte das definições:**
  - existentes: em código (`hubToolSchemas()` em `src/core/Chat.cpp:297`, `roomToolSchemas()` em `src/core/Features.cpp:3515`, `channelToolSchemas()` em `src/core/Features.cpp:6541`);
  - novas: os `inputSchema` em [`schemas/hub-tools.schema.json`](schemas/hub-tools.schema.json).
- **Migração:** na F0 as existentes passam para o mesmo JSON, que vira a fonte única carregada pelo `HubServer`.

## 1. Catálogo

| Ferramenta | O que faz | Escopos | Estado |
|---|---|---|---|
| `ask_user` | Cartão de pergunta ao dono; a escolha volta como mensagem | todos | existe |
| `propose_routine` | Propõe rotina (cartão `zabot:routine:`) | chat | existe |
| `request_app` | Pede conexão de app (`connect_app`/`approve_app`) | chat | existe |
| `attach_file` | Anexa arquivo à resposta (blob + `ev_blobs`) | todos | existe |
| `list_teammates` | Lista colegas disponíveis | chat, canal | existe |
| `message_agent` | Pedido a outro agente; resposta chega como mensagem nova | chat, canal, tarefa | existe; F1 ganha `kind`, `refs`, `priority` opcionais |
| `find_tools` / `call_tool` | Descoberta e chamada nos conectores (gateway MCP) | todos | existe; F1 ganha hash fixado e política |
| `whatsapp_read` / `whatsapp_act` | Leitura e ações no WhatsApp pelo sidecar | chat, canal | existe |
| `browser_navigate`, `browser_snapshot`, `browser_act`, `browser_evaluate` | Navegador interno (atendido pela UI provedora) | chat | existe |
| `room_handoff`, `mail_send`, `mail_reply`, `mail_inbox`, `file_share`, `file_list`, `file_fetch` | Ferramentas de sala | sala | existe |
| `task_create` | Cria subtarefa no DAG (o roteador escolhe o agente se omitido) | orquestrador, implementar | F1 |
| `task_status` | Estado de uma ou mais tarefas, sem esperar | orquestrador, implementar | F1 |
| `task_wait` | Espera orientada a evento (≤ 60 s por chamada, repetível) | orquestrador, implementar | F1 |
| `task_result` | Resumo, branch, diffstat, verificação, artefatos | orquestrador, implementar, revisar | F1 |
| `task_cancel` | Cancela, por padrão em cascata | orquestrador | F1 |
| `handoff` | Passa a vez com handoff compacto (veja `agentes-nativos-e-rotatividade.md` §6) | sala, run | F1 |
| `board_read` / `board_write` | Quadro do run (`me_board`), com CAS por `expected_version` | todos do run | F1 |
| `artifact_put` / `artifact_get` | Artefatos por referência (`me_artifacts`, `ev_blobs`) | todos do run | F1 |
| `agents_available` | Candidatos do rodízio para um papel: quente/frio, folga de cota, latência média | orquestrador | F1 |

## 2. Escopos por papel

O token do principal (`id_principals.permissions_json`) define o conjunto de ferramentas que o `tools/list` devolve. O `zabot-hub-bridge` recebe o token por `ACP_HUB_TOKEN`; no MCP-over-ACP o escopo vem da própria sessão.

| Papel | Ferramentas |
|---|---|
| `orquestrador` | `task_*`, `board_*`, `artifact_get`, `agents_available`, `message_agent`, `ask_user` |
| `implementar` | `task_create` (só `depth < 3`), `task_status`, `task_wait`, `task_result`, `board_*`, `artifact_*`, `handoff`, `message_agent`, `ask_user`, `attach_file`, `find_tools`, `call_tool` |
| `revisar` | `task_result`, `board_*`, `artifact_*`, `message_agent`, `handoff` (somente leitura no worktree) |
| `sala` | Ferramentas de sala + `handoff`, `board_*` |
| `canal` | `whatsapp_*`, `message_agent`, `list_teammates` (como hoje) |
| `chat` | Conjunto atual do chat + `task_create` se o bot tiver papel de orquestrador |

## 3. Regras de latência (INV-10)

- Toda ferramenta responde sem polling. `task_wait` acorda no primeiro evento relevante (`until: "any"`) ou quando todas terminam (`until: "all"`).
- Handlers não fazem IO síncrono no caminho crítico. A escrita vai para o `StoreWriter`, e o ack sai após o commit agrupado (SLO-01).
- `handoff` e `message_agent` para destino quente geram `session/prompt` imediato (SLO-02).

## 4. Respostas

- Texto curto em PT-BR para o agente, mais `structuredContent` com os campos da tabela `x-outputs` do schema.
- Erros com `isError: true` e uma mensagem acionável (ex.: "orçamento do run esgotado: peça ao dono com ask_user").
