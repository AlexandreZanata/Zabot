---
id: baseline-estado-atual
titulo: Estado atual da base (reconstrução)
status: vigente
atualizado: 2026-12-18
relacionados: [arq-visao-geral, docs/status.md]
---

# Estado atual da base (reconstrução)

> Descreve o código **como ele está hoje** (monólito). A arquitetura-alvo está em
> [`docs/arquitetura/`](../arquitetura/visao-geral.md) e o mapa de migração em
> [`docs/ai/modulos.yaml`](../ai/modulos.yaml).

## Estrutura do repositório

```
CMakeLists.txt              build Qt 6 (Quick, Controls2, Qml, Svg, Sql, Network)
src/main.cpp                cria os singletons, provedores de imagem e carrega o QML
src/core/Util.h             caminhos de dados, leitura/escrita JSON, recursos
src/core/AppItems.h/.cpp    App, Ui, Background, Updates, Attention, AgentFolders, Actions
src/core/ImageProviders.*   image://icon, image://avatar, Avatars
src/core/MarkdownSupport.*  Markdown (blocos, texto plano, realce, imagens, diagramas)
src/core/Bots.*             Bots (catálogo de provedores + agentes persistidos + modelo)
src/core/Chat.*             Chat, MessagesModel, TerminalView
src/core/Features.*         Connectors, Setup, Routines, Drafts, Usage, Approvals, Rooms,
                            Runtimes, Knowledge, Store, Search, Activity, Consoles, Browsers,
                            canais (WhatsApp/Telegram/Discord)
ui/qml/                     140 arquivos QML/JS recuperados (árvore original do módulo Zabot)
ui/assets/                  ícones, logos, avatares, conectores, catálogo, temas, páginas HTML
ui/qmltypes/                zabot_ui_qt.qmltypes (contrato do módulo QML)
docs/                       engenharia reversa, arquitetura e status
```

## Módulo QML `Zabot`

O `CMakeLists.txt` registra os 140 arquivos com `qt_add_qml_module(URI Zabot ...)` e
`Theme.qml` como singleton (`QT_QML_SINGLETON_TYPE`). O app carrega
`qrc:/qt/qml/Zabot/ui/qml/Main.qml`.

## Context properties (singletons C++)

| Nome QML | Classe C++ | Arquivo | Papel |
|---|---|---|---|
| `App` | `AppSingleton` | AppItems | tema (embutido/arquivo), contraste, escala de texto, movimento, idioma, `palette`, `chatColors`, `firstRun` |
| `Ui` | `UiState` | AppItems | `value/setValue` em `ui-state.json`, `navigate` (sinal `navigateRequested`) |
| `Background` | `BackgroundSingleton` | AppItems | segundo plano/autostart/`quit()` |
| `Updates` | `UpdatesViewModel` | AppItems | máquina de estados da atualização (sem updater neste build) |
| `Attention` | `AttentionSingleton` | AppItems | nível de atenção por agente, sinais `notice` |
| `AgentFolders` | `AgentFoldersViewModel` | AppItems | pastas extras liberadas (`agent-folders.json`) |
| `Actions` | `ActionsSingleton` | AppItems | copiar, abrir pasta/arquivo/URL/terminal, pré-visualizar |
| `Avatars` | `AvatarsSingleton` | ImageProviders | lista de avatares, paleta, cor nativa, retângulo dos olhos |
| `Markdown` | `MarkdownSupport` | MarkdownSupport | `blocks`, `plainText`, `highlight`, `imageUrl`, `isWebLink`, `diagram` |
| `Bots` | `BotsViewModel` | Bots | modelo da lista de agentes + catálogo de provedores + save/patch/export |
| `Chat` | `ChatViewModel` | Chat | tópicos, abas, mensagens, envio, fila, fixadas, contexto |
| `Connectors` | `ConnectorsViewModel` | Features | 13 conectores + personalizados, estado, login |
| `Setup` | `SetupViewModel` | Features | status/instalação de CLIs, contas |
| `Routines` | `RoutinesViewModel` | Features | rotinas por agente (`routines/<bot>.json`) |
| `Drafts` | `DraftsViewModel` | Features | criação de agente por descrição |
| `Usage` | `UsageViewModel` | Features | uso por provedor (desligado neste build) |
| `Approvals` | `ApprovalsViewModel` | Features | aprovações/regras |
| `Rooms` | `RoomsViewModel` | Features | canais compartilhados (`rooms.json`) |
| `Runtimes` | `RuntimesViewModel` | Features | runtimes gerenciados e modelos locais |
| `Knowledge` | `KnowledgeViewModel` | Features | instruções, memórias e habilidades (`knowledge.json`) |
| `Store` | `StoreViewModel` | Features | catálogo da loja (`store/catalog.json`) |
| `Search` | `SearchViewModel` | Features | busca em `bt_chat` (SQLite) com `SearchResultsModel` |
| `Activity` | `ActivityViewModel` | Features | atividade dos agentes com `ActivityItemsModel` |
| `Consoles` | `ConsolesViewModel` | Features | terminais (desligado) |
| `Browsers` | `BrowsersViewModel` | Features | ponte do navegador interno (desligado) |
| `WhatsApp`/`Telegram`/`Discord` | `ChannelViewModel` | Features | canais de mensagens (sem sidecar; `present=false`) |

Tipos C++ registrados para QML: `TerminalView`, `MessagesModel` (módulo `Zabot` 1.0).

## Provedores de imagem

- `image://icon/<nome>/<rrggbb>` — abre `:/assets/icons/<nome>.svg` ou
  `:/assets/logos/<nome>.svg` (prefixo `logo-`), troca `currentColor` por `#rrggbb` e
  rasteriza com `QSvgRenderer` no tamanho pedido (respeita densidade via `sourceSize`).
- `image://avatar/<ícone>/<cor|native>/<body|eyes>` — usa os SVGs de avatar (64×64) com
  grupos `*-body`, `*-details` e `*-eyes`. `body` remove os olhos e aplica a cor do agente
  (corpo na cor, detalhes 30% mais escuros); `eyes` isola o grupo dos olhos para o efeito
  de piscar do `Avatar.qml`.

## Dados

- Diretório de dados: `~/.local/share/zabot` (sobrescrevível por `ZABOT_DATA_DIR`).
- Agentes: lidos/gravados em `bots/<id>.json` no formato original (formato 1); campos extras
  de UI (`pinned`, `muted`, `hidden`, `unread`) ficam no mesmo JSON.
- Chat: lê tópicos e mensagens de `zabot.db` (`bt_topics`, `bt_chat`). Mensagens novas,
  rascunhos, fixadas e tópicos criados neste build ficam em `local-chat.json` (overlay
  local, sem alterar o banco do app original).
- Estado de provedores: `providers-state.json`; preferências: `prefs.json`; pastas:
  `agent-folders.json`; conhecimento: `knowledge.json`; rotinas: `routines/<bot>.json`;
  canais: `rooms.json`; runtimes: `runtimes-state.json`; contas: `accounts.json`;
  conectores: `connectors/state.json` e `connectors/custom.json`.

## Menu de telas (QML recuperado, sem alterações)

- **Agentes**: lista (`AgentList`), conversa (`ChatPage`, `MessageItem`, `Composer`,
  `MessageItem`/Markdown), criação (`CreatePage`, `BotForm`, `DraftPanel`), painel do agente
  (`ToolsPanel`: configurações `SettingsPanel` com Aparência/Provedores/Idioma/Rotinas/
  Permissões/Memórias/Habilidades/Instruções/Apps/Notificações/Avançado/Exportar, arquivos,
  terminal, tópicos, navegador, PDF).
- **Canais**: `ChannelPage`, `NewChannelDialog`.
- **Atividade** (`ActivityPage`), **Loja** (`StorePage`, `ConnectorPage`, `WhatsApp/Telegram/
  Discord`), **Configurações** (`SettingsPage`: Aparência, Provedores, Runtimes, Atualizações,
  etc.), **Busca global** (`SearchDialog`), **Paleta de comandos** (`CommandPalette`),
  **Primeiros passos** (`FirstRunChecklist`), **Atualização** (`UpdateBanner`,
  `UpdateRequiredOverlay`).

## Build

```bash
cmake -S . -B build -DCMAKE_PREFIX_PATH=/tmp/opencode/Qt/6.8.3/gcc_64 -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
./build/zabot
```

Requisitos: Qt 6.8.3 (Core, Gui, Qml, Quick, QuickControls2, Svg, Sql, Network,
WebEngineQuick, PdfQuick) e CMake 3.21+. Os módulos QtWebEngine/QtPdf/QtWebChannel/
QtPositioning vêm do instalador `aqt` (`-m qtwebengine qtpdf qtwebchannel qtpositioning`).
O binário original foi compilado com Qt 6.8.3 e usa `font.features` (Qt 6.7+); com Qt 6.5 o
`UsageProviderPanel.qml` não carrega. A instalação usada aqui foi obtida com
`aqt install-qt linux desktop 6.8.3 linux_gcc_64` (caminho de exemplo acima).
`App.webEngine` e `App.pdfViewer` são `true`: o navegador interno (`BrowserView.qml`,
QtWebEngine) e o visualizador de PDF (`PdfPreview.qml`, QtQuick.Pdf) originais são usados.
