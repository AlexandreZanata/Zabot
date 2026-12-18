# Engenharia reversa — zabot 0.6.4-1

Alvo: `/opt/zabot/usr/bin/zabot-desktop` (pacote Debian `zabot 0.6.4-1`, homepage
`https://flabot.app`), instalado em `/opt/zabot`, com dados em `~/.local/share/zabot`.

Ferramentas: `readelf`, `objdump`, `strings`, Python 3 (`pyelftools`, `zstandard`) e execução
do app real para introspecção de dados. Método guiado pela skill REA
(`smartworldarafath/REA_Skill`: `reverse-engineer-anything`, `rea-full-code-recovery`,
`rea-owner-authorization`).

## 1. Inventário do pacote

| Componente | Caminho | Tecnologia |
|---|---|---|
| UI desktop | `/opt/zabot/usr/bin/zabot-desktop` (19 MB, PIE, stripped) | C++ + Qt 6.8.3 (Quick, Controls, Qml, WebEngine, Svg, Sql) |
| Bridge do hub | `/opt/zabot/usr/bin/hub_bridge` | C++ (não stripped) |
| Sandbox | `/opt/zabot/usr/bin/sandbox_exec` | C++ (não stripped) |
| Sidecars de canais | `zabot-whatsapp`, `zabot-telegram`, `zabot-discord` | Go estático |
| Node embutido | `/opt/zabot/node/bin/node` (v22.23.5) + npm | Node.js |
| Lançador | `/opt/zabot/AppRun` | shell |
| Dados do usuário | `~/.local/share/zabot` | SQLite (`zabot.db`), JSONs, runtimes |

O desktop é um app Qt Quick: a lógica de negócio fica em C++ (namespace `zabot::*`, RTTI
presente) e a interface inteira em QML (`import Zabot`), com arquivos embutidos no binário.

## 2. Recuperação dos QMLs e assets

O `.rodata` do binário contém três áreas de recursos:

1. **Bundle QML/JS** em `0xfa0e00..0xff72dd`: 140 entradas `[u32 big-endian tamanho][bytes]`,
   alternando QML/JS em texto puro e blocos `zstd` (magic `28 b5 2f fd`). A tabela de nomes
   UTF-16 em `0xf9f8e0..0xfa0e00` lista os 140 arquivos na mesma ordem; o `qmltypes`
   descomprimido em `0xf9e4e2` (zstd, 7.648 bytes) dá a árvore `qml/components`,
   `qml/features/...`, `qml/theme/Theme.qml` (singleton).
   Resultado: **140 arquivos, 26.801 linhas** em `ui/qml/`.
2. **Bundle de assets** em `0xff93bf..0x10161e8`: 109 entradas no mesmo formato:
   - `store/catalog.json` (7 modelos de agente e 6 habilidades da loja),
   - 92 SVGs: 30 logos de provedores/apps, 7 avatares (com grupos `*-body`, `*-details`,
     `*-eyes`), 55 ícones de interface,
   - 13 manifestos de conectores (`github`, `obsidian`, `linear`, `x`, `vercel`, `discord`,
     `notion`, `cloudflare`, `hostinger`, `figma-desktop`, `canva`, `figma`, `gitlab`),
   - 2 páginas HTML de retorno de login (`login_failed.html`, `login_received.html`),
   - `logos/index.json` (regras provedor → logo, zstd em `0xfff44a`).
3. **Blocos avulsos**: temas `dark.json` e `light.json` (C strings em `0xff8944` e `0xff8e84`),
   `zabot_ui_qt.qmltypes`, `providers.json` em `zstd` (`0xfff448`).

O script `tools/extract_resources.py` reproduz toda a extração a partir do binário.

### `startup.qml`
O único arquivo QML não presente no bundle é `startup.qml`, referenciado como
`qrc:/zabot/startup.qml` na tabela de strings do cache QML (0xf9c4a8). Ele é a tela de
abertura/atualização; não foi possível recuperar seu texto (fica no cache compilado
`.qmlc`/bytecode). O app reconstrói essa etapa carregando `Main.qml` diretamente.

## 3. Arquitetura C++ observada

Nomes de RTTI e strings de metadados em `.rodata` revelam os módulos C++ (namespace `zabot`):

- `kernel`, `platform` (thread pool, IO, PTY, tracer, watchdog), `events` (SQLite event store
  com blobs zstd, FTS5), `execution` (sessões, efeitos, snapshots, transcrição),
  `orchestration`, `acp_gateway` (ACP: `initialize`, `session/new`, `session/prompt`,
  `session/steering`, `_session/steering`), `bots` (definições, rotinas, chat, dragões),
  `agents` (catálogo, contas, instalação de runtimes, modelos locais), `connectors`,
  `rooms` (canais compartilhados com agentes), `channels` (WhatsApp/Telegram/Discord via
  sidecars), `memory`, `policy` (aprovações e regras), `sandbox`, `secrets` (keyring /
  secret-tool), `terminal`, `telemetry`, `usage`, `update`, `workspaces` (git worktrees),
  `headless` (control server), `hub` (HTTP local em 127.0.0.1), `identity`, `ui_qt`.
- `zabot::ui_qt` expõe os singletons QML (context properties):
  `App`, `Ui`, `Bots`, `Chat`, `Updates`, `Connectors`, `Setup`, `Routines`, `Drafts`,
  `Usage`, `Approvals`, `Rooms`, `Runtimes`, `Knowledge`, `Store`, `Search`, `Activity`,
  `Consoles`, `Browsers`, `Actions`, `Avatars`, `Attention`, `AgentFolders`, `Background`,
  `Markdown`, `WhatsApp`, `Telegram`, `Discord`.
- Classes C++ registradas/expostas: `BotsViewModel` (QAbstractListModel), `MessagesModel`,
  `MarkdownBlocksModel`, `TerminalView`, `KeyedListModel`, `BrowserBridge`, `AvatarInfo`,
  provedores de imagem `image://icon/<nome>/<hex>` e `image://avatar/<ícone>/<cor>/<body|eyes>`
  (SVG dos ícones com `currentColor` trocado pela cor; avatares em camadas corpo/olhos).
- O `Main.qml` usa `ApplicationWindow` com trilho (`NavRail`), lista de agentes, conversa,
  painel de ferramentas (configurações do agente, arquivos, terminal, tópicos, navegador),
  loja, atividades e configurações globais — 26.801 linhas de QML recuperadas.

## 4. Persistência do app original

- `~/.local/share/zabot/bots/<id>.json`: definição do agente (formato 1: `agent`, `appearance`,
  `approvals`, `budget`, `limits`, `instruction`, `model`, `effort`, `name`, `routines`,
  `timezone`...).
- `~/.local/share/zabot/bots/<id>/work/`: pasta de trabalho do agente.
- `~/.local/share/zabot/zabot.db`: SQLite com tabelas `bt_bots`, `bt_topics`, `bt_chat`,
  `bt_queue`, `bt_queue_state`, `bt_routines`, `bt_runs`, `bt_state`, `bt_agent_options`,
  `ev_*`, `ex_*`, `me_*` (FTS5 trigram), `po_*` (aprovações/regras), `rm_*` (canais),
  `te_*` (telemetria/uso), `ws_*` (workspaces), `ag_*` (contas/agentes), `id_*`, `or_*`.
- `~/.local/share/zabot/ui-state.json`: estado da UI (área, bot aberto, abas, tema).
- `~/.local/share/zabot/accounts/`, `runtimes/`, `connectors/`, `channels/`, `themes/`,
  `skills-lock/`, `workspaces/`, `logs/`.

O chat é gravado em `bt_chat` (colunas `message_id, topic_id, role, text, options, card,
answer, at_ms, kind, subject, mentions, held, attachments, pinned_at_ms`); `options` usa
`\x1f` entre rótulo/descrição e `\x1e` entre opções.

## 5. Reconstrução

O projeto em `src/` reimplementa em C++/Qt 6 os singletons consumidos pelo QML recuperado,
com as mesmas assinaturas de propriedades, métodos, sinais e papéis de modelo, e reutiliza
os 140 arquivos QML e os assets extraídos. Ver `docs/arquitetura.md` e `docs/status.md`.
