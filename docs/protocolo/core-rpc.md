---
id: core-rpc
titulo: Protocolo core-rpc v1 (UI/CLI ↔ zabotd)
status: vigente
versao_protocolo: "1.0"
atualizado: 2026-12-18
relacionados: [ADR-0001, ADR-0006, arq-ui]
schema: docs/protocolo/schemas/core-rpc.schema.json
---

# Protocolo core-rpc v1

Contrato entre os clientes (UI `zabot`, `zabotctl`) e o núcleo (`zabotd`).
- **F0–F1:** é a interface `CoreApi` em processo (`InProcessCore`), com as mesmas mensagens.
- **F2:** passa a trafegar no socket (`RemoteCore`).
- **Fonte da verdade das formas:** [`schemas/core-rpc.schema.json`](schemas/core-rpc.schema.json).

## 1. Transporte

| Item | Valor |
|---|---|
| Socket | `$XDG_RUNTIME_DIR/zabot-orq/core.sock` (diretório 0700, socket 0600) |
| Autenticação | `SO_PEERCRED`: uid do cliente = uid do daemon |
| Moldura | JSON-RPC 2.0, uma mensagem por linha (NDJSON), UTF-8 |
| Tamanho máximo | 16 MiB por mensagem; conteúdo grande vai por referência `sha256` |
| Direção | Bidirecional: o servidor também faz requisições ao cliente (seção 6) |

## 2. Handshake

A primeira mensagem do cliente é obrigatoriamente `core/hello`.

```json
{"jsonrpc":"2.0","id":1,"method":"core/hello","params":{
  "protocol":"1.0",
  "client":{"name":"zabot-ui","version":"0.7.0","instance":"01JFZ9…"},
  "capabilities":{"providers":["browser"],"coalesce_ms":33}
}}
```

```json
{"jsonrpc":"2.0","id":1,"result":{
  "protocol":"1.0",
  "server":{"name":"zabotd","version":"0.7.0"},
  "epoch":"01JFZ8…",
  "last_seq":48213,
  "features":["tasks","pool","router","rooms.turn_policies","browser_provider"]
}}
```

Major diferente → erro `-32050 protocol_mismatch`; a UI mostra `UpdateRequiredOverlay.qml`.

## 3. Estado: snapshot + eventos

1. `state/snapshot {models:[…]}` → `{seq, models:{…}}`: o estado de leitura que alimenta o `ClientStore`.
2. `events/subscribe {from_seq, streams?}` → notificações `event` com `seq` crescente. O cliente guarda o último `seq` e reassina a partir dele ao reconectar.
3. Eventos duráveis vêm do `ev_events` após o commit (INV-06). Catálogo em [`docs/ai/eventos.yaml`](../ai/eventos.yaml).

```json
{"jsonrpc":"2.0","method":"event","params":{
  "seq":48214,"id":"01JFZA…","type":"orchestration.task_created",
  "stream":"task:01JFZA…","version":1,"at_ms":1766059200000,
  "payload":{"task_id":"01JFZA…","run_id":"01JFZ9…","title":"Implementar parser","role":"implementar"}
}}
```

**Modelos do snapshot:**
`bots`, `topics`, `messages:<topic_id>` (sob demanda), `rooms`, `routines`, `connectors`, `setup`, `runtimes`, `usage`, `knowledge`, `approvals`, `activity`, `runs`, `tasks`, `pool`, `channels:<plataforma>`, `updates`.

## 4. Métodos por namespace

Nomes no estilo do ACP: `namespace/verbo_em_snake_case`. Todo método que muda estado aceita `client_op_id` (ULID) para idempotência.

| Namespace | Métodos | Objeto QML servido |
|---|---|---|
| `core` | `hello`, `ping` | — |
| `state` / `events` | `snapshot`, `subscribe`, `unsubscribe` | Todos (proxy) |
| `bots` | `save`, `patch`, `remove`, `duplicate`, `export`, `probe` | `Bots` |
| `chat` | `open_topic`, `new_topic`, `close_tab`, `enqueue`, `send_with_files`, `stop`, `answer`, `skip`, `resolve_app`, `pin`, `branch_from`, `cancel_request`, `queue_move`, `queue_take`, `queue_remove`, `queue_pause`, `queue_resume`, `ask_aside`, `save_draft`, `compact` | `Chat` |
| `agents` | `warm`, `pool_state`, `route_preview` | `Chat.warm`, `Activity` |
| `runs` | `create`, `cancel` | EXT-1 |
| `tasks` | `create`, `cancel`, `retry`, `resume`, `set_priority` | `Activity`, EXT-1 |
| `workspace` | `diff`, `checkpoints`, `revert`, `open_in_editor` | EXT-2 |
| `rooms` | `create`, `archive`, `reassign`, `stop`, `resume`, `reply`, `post`, `set_turn_policy` | `Rooms` |
| `routines` | `save`, `set_enabled`, `run_now`, `cancel`, `remove` | `Routines` |
| `approvals` | `decide` | `Approvals` |
| `policy` | `rules_add`, `rules_remove`, `folders_set` | `Approvals`, `AgentFolders` |
| `connectors` | `connect`, `disconnect`, `set_enabled`, `set_access`, `set_agent`, `login_begin`, `login_finish`, `login_cancel`, `custom_add`, `custom_remove` | `Connectors` |
| `setup` | `check`, `install`, `cancel_install`, `account_create`, `account_rename`, `account_remove`, `account_set_default`, `login_start`, `login_code`, `login_cancel` | `Setup` |
| `runtimes` | `install`, `update`, `remove`, `cancel`, `check`, `detect_local`, `set_managed_first`, `set_auto_update` | `Runtimes` |
| `usage` | `refresh`, `set_enabled` | `Usage` |
| `knowledge` | `instructions_save`, `note_add`, `note_remove`, `skill_save`, `skill_remove` | `Knowledge`, `Store` |
| `drafts` | `generate`, `cancel`, `edit`, `redo`, `accept`, `create` | `Drafts` |
| `search` | `query` | `Search` |
| `terminal` | `open`, `input`, `resize`, `close` | `Consoles` |
| `channels` | `link`, `cancel_link`, `set_setting`, `set_orchestrator`, `groups_load`, `group_add`, `contact_add`, `allowed_remove`, `set_read_only`, `approve`, `decline`, `pause`, `reconnect`, `disconnect` (com `platform`) | `WhatsApp`, `Telegram`, `Discord` |
| `updates` | `check`, `download`, `restart`, `cancel_restart`, `dismiss_banner` | `Updates` |
| `providers` | `register`, `unregister` | `Browsers` |

## 5. Notificações efêmeras

Não persistidas, agregadas pelo servidor a cada `coalesce_ms` (padrão 33 ms), com descarte do intermediário sob pressão.

| Método | Params | Alimenta |
|---|---|---|
| `turn/delta` | `session_key`, `text?`, `thought?`, `blocks?` | `Chat.partial`, `partialBlocks` |
| `turn/status` | `session_key`, `busy`, `activity`, `activity_text`, `current_tool`, `tools`, `turn_started` | `Chat.busy`, `tools`, `StatusLine` |
| `pool/state` | Entradas do pool (agente, conta, estado, quente desde) | `Activity` |
| `terminal/output` | `console_id`, `data` | `TerminalView` |

## 6. Requisições do servidor ao cliente

O cliente que registrou `providers/register {kind:"browser"}` recebe `browser/navigate`, `browser/snapshot`, `browser/act` e `browser/evaluate` (as ferramentas do hub de mesmo nome) e responde `{ok, text, image_png?}`. Sem provedor registrado, as ferramentas `browser_*` respondem "indisponível" ao agente.

## 7. Erros

| Código | Nome | Quando |
|---|---|---|
| -32700, -32600, -32601, -32602, -32603 | Padrão JSON-RPC | Parse, requisição, método, parâmetros, interno |
| -32001 | `not_found` | Entidade inexistente |
| -32002 | `conflict` | Falha de CAS ou versão (ex.: `board_write` com `expected_version`) |
| -32003 | `denied_by_policy` | `PolicyEngine` negou |
| -32004 | `budget_exceeded` | Orçamento do run/tarefa esgotado |
| -32005 | `unavailable` | Agente, conta ou provedor indisponível |
| -32006 | `invalid_state` | Transição de estado inválida |
| -32050 | `protocol_mismatch` | Versão major incompatível |
| -32060 | `draining` | `zabotd` em drenagem para atualização |
| -32070 | `overloaded` | Fila de saída do cliente excedida; reassinar a partir do último `seq` |

`error.data` traz `{code_name, detail, retry_after_ms?}`.

## 8. Idempotência e ids

- **Ids:** ULID gerados pelo **cliente** para criações (`rooms/create`, `tasks/create`, `terminal/open`), o que permite retorno síncrono no QML.
- **Repetição segura:** `client_op_id` é deduplicado por 24 h (`or_idempotency`, principal `client:<instance>`).

## 9. Contrapressão

- Fila de saída por cliente limitada a 8 MiB.
- Efêmeros: colapsados por chave (o último vence).
- Duráveis nunca são descartados. Se a fila estoura, o servidor envia `-32070 overloaded`, fecha a conexão, e o cliente reassina a partir do último `seq`.

## 10. Versionamento

- `protocol` em `MAJOR.MINOR`. MINOR só adiciona (métodos, campos opcionais, eventos); MAJOR quebra.
- `features` anuncia capacidades opcionais. O cliente ignora campos desconhecidos.
- Mudou algo aqui? Atualize o schema e os testes de contrato no mesmo PR (INV-14).
