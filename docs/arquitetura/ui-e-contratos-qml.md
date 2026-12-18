---
id: arq-ui
titulo: UI e contratos QML
status: vigente
atualizado: 2026-12-18
relacionados: [ADR-0001, INV-02, INV-03, INV-04, EXT-1, EXT-2]
---

# UI e contratos QML

A UI é o QML original: 140 arquivos, módulo `Zabot`, carregado de `qrc:/qt/qml/Zabot/ui/qml/Main.qml`. O visual não é reescrito. O que muda é **o que está atrás dos 28 objetos de contexto**.

## 1. Os 28 objetos de contexto

"Membros" = membros distintos acessados diretamente no QML (contagem de 2026-12-18). **UI** = continua local. **Proxy** = passa a ler do `ClientStore` e enviar comandos ao núcleo.

| Objeto | Classe [existe] | Arquivo atual | Membros | Alvo |
|---|---|---|---|---|
| `Chat` | `ChatViewModel` (+ `MessagesModel`) | `src/core/Chat.*` | 71 | Proxy (`MessagesModel` fica na UI) |
| `Bots` | `BotsViewModel` | `src/core/Bots.*` | 44 | Proxy |
| `Updates` | `UpdatesViewModel` | `src/core/AppItems.*` | 24 | Proxy (`UpdateService`) |
| `Connectors` | `ConnectorsViewModel` | `src/core/Features.*` | 22 | Proxy |
| `Setup` | `SetupViewModel` | `Features` | 21 | Proxy |
| `App` | `AppSingleton` | `AppItems` | 20 | UI |
| `Drafts` | `DraftsViewModel` | `Features` | 17 | Proxy (gera via agente nativo) |
| `Runtimes` | `RuntimesViewModel` | `Features` | 16 | Proxy |
| `Rooms` | `RoomsViewModel` | `Features` | 15 | Proxy |
| `Routines` | `RoutinesViewModel` | `Features` | 14 | Proxy |
| `Usage` | `UsageViewModel` | `Features` | 11 | Proxy |
| `Actions` | `ActionsSingleton` | `AppItems` | 10 | UI |
| `Knowledge` | `KnowledgeViewModel` | `Features` | 9 | Proxy |
| `Browsers` | `BrowsersViewModel` | `Features` | 9 | UI (provedora `browser`) |
| `Markdown` | `MarkdownSupport` | `src/core/MarkdownSupport.*` | 6 | UI |
| `Approvals` | `ApprovalsViewModel` | `Features` | 6 | Proxy (`PolicyEngine`) |
| `AgentFolders` | `AgentFoldersViewModel` | `AppItems` | 6 | Proxy (regras `fs.*`) |
| `Activity` | `ActivityViewModel` | `Features` | 6 | Proxy (quadro de tarefas) |
| `Search` | `SearchViewModel` | `Features` | 5 | Proxy (FTS5) |
| `Store` | `StoreViewModel` | `Features` | 4 | UI (catálogo) + proxy (instalação) |
| `Consoles` | `ConsolesViewModel` | `Features` | 4 | Proxy (`PtyService`) |
| `Background` | `BackgroundSingleton` | `AppItems` | 4 | UI + units systemd |
| `Avatars` | `AvatarsSingleton` | `src/core/ImageProviders.*` | 4 | UI |
| `Attention` | `AttentionSingleton` | `AppItems` | 4 | UI (derivado de eventos) |
| `Ui` | `UiState` | `AppItems` | 3 | UI |
| `WhatsApp` | `ChannelViewModel` | `Features` | 2 | Proxy (`ChannelService`) |
| `Telegram` | `ChannelViewModel` | `Features` | 1 | Proxy |
| `Discord` | `ChannelViewModel` | `Features` | 1 | Proxy |

Tipos registrados [existe]: `TerminalView` e `MessagesModel` (módulo `Zabot` 1.0). Provedores de imagem: `image://icon`, `image://avatar`.

## 2. Padrão ClientStore (como o QML continua igual)

1. Ao conectar, o proxy pede `state/snapshot` e assina `events/subscribe` a partir do `seq` (veja [core-rpc](../protocolo/core-rpc.md)).
2. **Getters síncronos** que o QML chama respondem do cache em memória: `Routines.forBot`, `Rooms.history`, `Rooms.room`, `Setup.status`, `Setup.accounts`, `Connectors.all`, `Connectors.connector`, `Knowledge.notes`, `Chat.topics`, `Usage.provider`, entre outros.
3. **Propriedades `revision`** já existem em `Connectors`, `Routines`, `Rooms`, `Knowledge` e nos canais, e o QML já reconsulta quando elas mudam. Evento chega → cache atualiza → `revision++`.
4. **Comandos** viram chamadas assíncronas. Quando o QML espera retorno imediato, o proxy resolve localmente:

| Chamada | Retorno hoje | Como o proxy resolve |
|---|---|---|
| `Rooms.create` | id (`QString`) | Gera ULID no cliente e envia com o comando (idempotente) |
| `Routines.save` | `int` (validação) | Valida localmente com as mesmas regras; confirma pelo evento |
| `Consoles.open` | id (`QString`) | ULID no cliente; o PTY nasce no núcleo |
| `Rooms.folder` | caminho | Calculado a partir do manifesto (mesmo uid) |
| `Chat.saveAttachment` | caminho | A UI copia o blob direto do disco (somente leitura) |

5. **Atualização otimista** onde o QML espera efeito imediato (ex.: `Bots.patch`), com reversão se o núcleo rejeitar.
6. **Streaming:** `Chat.partial` e `partialBlocks` recebem deltas agregados a cada 33 ms (SLO-05). O `MarkdownSupport` processa blocos fora da thread da UI.

## 3. Pontos de extensão aprovados (INV-02)

Únicas edições permitidas nos 140 QML. Cada uma exige ADR próprio e captura antes/depois.

| ID | Arquivo | Linhas | O que entra | Fase |
|---|---|---|---|---|
| EXT-1 | `ui/qml/Main.qml` | `areas` (l. 23), paleta de comandos (l. 350), `Loader` de áreas (l. 589) | Área "Tarefas": grafo de runs/tarefas, PR/CI | F2 |
| EXT-2 | `ui/qml/features/bots/ToolsPanel.qml` | `entries` (l. 57) e mapa de páginas em `open()` (l. 66) | Painel "Alterações": diff, checkpoints, desfazer | F1 |

Telas novas ficam em `ui/qml/features/tasks/` e usam só `Theme`, `components/` e ícones existentes.

## 4. Reuso sem tocar no QML

| Necessidade do orquestrador | Contrato reutilizado |
|---|---|
| Lista de tarefas em execução | `Activity.items` (`kind="topic"`, `waiting`, `since`, `tool`, `stopTopic`) |
| Conversa da tarefa | Tópico do bot (`Chat.topics`, `TopicTab`) |
| Run multiagente | Sala (`Rooms`, `ChannelPage`) |
| Regras por agente | `bot.permissions` (`PermissionsPage`) |
| Failover entre fornecedores | `bot.fallback` (`FallbackPage`, "Modelos de reserva") |
| Pré-aquecimento | `Chat.warm()`, `Chat.warming` |
| Fila e prioridade | `Chat.queue`, `moveQueued`, `pauseQueue` |
| Atualização incompatível | `UpdateRequiredOverlay.qml` + `Updates.requirement` |
