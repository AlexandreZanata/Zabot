# Status da reconstrução

> Estado verificado da base em 2026-12-18. O que vem a seguir está em
> [`docs/plano/fases.md`](plano/fases.md); a arquitetura-alvo, em [`docs/arquitetura/`](arquitetura/visao-geral.md).

## Recuperado do binário 0.6.4-1 (fiel ao original)

- 140 arquivos QML/JS (26.801 linhas) com a árvore original do módulo `Zabot`.
- 92 SVGs: 30 logos, 7 avatares e 55 ícones de interface (+ `allow-folder.svg` recriado).
- 13 manifestos de conectores, catálogo da loja (7 agentes, 6 habilidades), 2 páginas HTML
  de login, índice de logos de provedores, temas embutidos escuro/claro.
- Contrato `zabot_ui_qt.qmltypes` e superfície completa de propriedades/métodos/sinais dos
  28 singletons usados pelo QML.
- Esquema do banco SQLite (`zabot.db`) e formato dos arquivos do agente (`bots/<id>.json`).
- Provedores de imagem `image://icon` e `image://avatar` com a mesma URL e os mesmos SVGs.

## Implementado em C++/Qt 6

### Interface e configuração
- Shell principal (`Main.qml`), trilho, lista de agentes, abas, painel de ferramentas,
  loja, atividade, configurações e diálogos — os 140 QMLs originais sem alteração.
- Aparência: temas embutidos + arquivos em `themes/`, contraste alto, escala do texto,
  movimento reduzido, idioma, persistência (`prefs.json`).
- `Ui` com `ui-state.json` (restaura área/bot/painéis/abas), `navigate`.
- `Background` (segundo plano/autostart), `Updates` (estado local), `Attention`,
  `AgentFolders`, `Actions` (copiar, abrir pasta/arquivo/URL/terminal, pré-visualização
  assíncrona de arquivos), `Avatars` (paleta, cor nativa, olhos).

### Agentes e catálogo
- Agentes lidos/gravados em `bots/<id>.json` no formato original; lista com busca,
  ordenação, filtros, fixar/silenciar/ocultar/não lido, duplicar, excluir (lixeira),
  exportar para Downloads, pasta de trabalho e medição de tamanho.
- Catálogo de provedores a partir de `zabot.db/ag_agents` + `runtimes/lock.json` +
  provedores embutidos: detecção de runtimes gerenciados e comandos no PATH, confiança,
  ativar/desativar, modelos e esforço reais de `bt_agent_options`, escolha padrão.
- `Bots.probe()` executa o agente via ACP (`initialize` + `session/new`) para ler
  `configOptions` reais quando o agente ainda não tem opções gravadas.
- Criação/edição com título, instrução, aparência, agente, modelo, esforço, conta,
  cor do chat, fuso e habilidades; criação por descrição (`Drafts`).

### Conversa e execução real de agentes (ACP)
- Cliente ACP v1 em C++ (`src/core/AcpClient.*`): JSON-RPC sobre stdio, `initialize`,
  `session/new`, `session/load` (retoma a sessão entre reinícios do app), `session/prompt`,
  `session/cancel`, `session/set_config_option`, `session/set_mode`, `fs/read_text_file`,
  `fs/write_text_file` e `session/request_permission`.
- Execução real de Claude Code, Codex, Gemini, OpenCode, Antigravity etc. com runtime
  gerenciado (`runtimes/lock.json`) ou comando do PATH/`npx`, diretório de trabalho do bot,
  variáveis de conta (`CLAUDE_CONFIG_DIR`, `CODEX_HOME`, `GEMINI_CLI_HOME`, `QWEN_HOME`).
- Contexto do bot no system prompt (instrução, nome, apresentação, instruções de
  conhecimento, rotinas, conectores e habilidades) via `systemPrompt` ACP quando o agente
  suporta (com fallback anexado ao primeiro prompt).
- Streaming em tempo real: `Chat.partial`/`partialBlocks` (markdown), ferramentas do turno
  (`Chat.tools`/`ToolRows`), linha de estado, parada (`session/cancel`), falhas.
- Aprovações de ferramentas: `session/request_permission` vira cartão em `Approvals.pending`
  (RequestsCard/ApprovalCard/ApprovalBanner); Permitir/Negar respondem a opção ACP
  correspondente e liberam o turno.
- Conectores MCP enviados em `session/new.mcpServers`: conectores de token (GitHub, X,
  Discord, Obsidian) e similares com credenciais próprias; HTTP com header Authorization ou
  stdio com env; status por bot.
- Leitura de tópicos e mensagens do `zabot.db`; mensagens novas, tópicos, fixadas e
  respostas de cartões são gravados também nas tabelas de projeção `bt_topics`/`bt_chat`
  do `zabot.db` (com overlay de segurança em `local-chat.json`, rascunhos e sessões ACP).
- Cartões de pergunta (responder/pular), fixar, ramificar, busca na conversa, fila,
  anexos (imagem/texto/arquivo), estimativa do anel de contexto, compactação (nova sessão).
- Ferramentas do hub via MCP-over-ACP no chat (`AcpClient::setAcpMcpTools`, servidor `hub`),
  com os textos e o comportamento do binário original: `ask_user` (cartão de pergunta;
  a escolha chega como próxima mensagem do dono), `propose_routine` (cartão `zabot:routine:`;
  aceitar cria a rotina via `Routines.save`), `request_app` (cartão `connect_app`/
  `approve_app`, inclusive `whatsapp`, resolvido pelo fluxo existente do `ChatPage`),
  `attach_file` (blob em `blobs/<sha256>` + `ev_blobs`/`ev_blob_refs`; o arquivo entra na
  resposta do agente como `files`/coluna `attachments`, com abrir/salvar pela cópia do blob),
  `list_teammates`, `message_agent` (linha `relay` asked/received na conversa de origem e
  resposta entregue ao agente que pediu), `find_tools`/`call_tool` (descoberta e chamada nos
  servidores MCP dos conectores via HTTP/stdio, com cache de `tools/list`) e
  `whatsapp_read`/`whatsapp_act` (contacts/chats/history/groups/group_info/read e
  send/react/delete/edit pelo sidecar). Resposta do dono com o agente ainda em turno é
  enfileirada e entregue ao fim do turno, sem resetar a sessão.
- Pré-visualização de arquivos (`Actions.loadPreview`) refeita para os kinds do
  `FilePreview.qml`: texto/markdown (com `blocks`), imagem, PDF e binário; leitura limitada
  a 512 KiB com `truncated`, binário classificado pelo primeiro trecho, `size` numérico.
- Prévia e horário dos agentes atualizados na lista; contagem de não lidas.

### Loja, conhecimento, rotinas, canais
- Loja: catálogo real, instalação de habilidades na biblioteca, criação de agente a partir
  de modelo com habilidades e fuso.
- Conhecimento: instruções, notas e habilidades por agente (`knowledge.json`), usadas no
  contexto do agente.
- Rotinas: CRUD por agente (`routines/<bot>.json`), agenda (diária, dias úteis, semanal,
  mensal, intervalo, uma vez, cron/manual), ativar/desativar, executar agora e agendador
  (timer de 30 s) com execução real via ACP, histórico em `routine-runs.json` e uso.
- Canais (`Rooms`): criar/listar/arquivar/parar/retomar, histórico local, postar mensagem
  e receber resposta real do agente dono da tarefa via ACP, com contexto da conversa.

### Contas, runtimes, conectores, terminal
- Contas lidas/gravadas em `zabot.db/ag_accounts` (criar, renomear, remover, padrão),
  detecção de login por credenciais no diretório da conta, comando de login por agente.
- Runtimes gerenciados: status real por `runtimes/lock.json`, consulta ao registro npm
  (`checkNow`), instalação/atualização real com npm embutido em
  `runtimes/<agent>/<version>`, cancelar e remover; detecção local de Ollama/LM Studio.
  `Setup.install` usa o mesmo instalador npm (os botões "Instalar" do seletor de modelos e
  dos provedores instalam o runtime de verdade).
- Conectores: catálogo real, estado em `connectors/clone-state.json` (não sobrescreve o
  `state.json` original), segredos em `connectors/secrets.json` (0600), conectar/desconectar,
  ativar, acesso leitura/escrita, agentes por conector, conectores personalizados.
- Terminal interno real: `Consoles` com PTY (`forkpty` + shell na pasta do bot), abas por
  bot, saída em `TerminalView` C++ (QPainter, teclado, scroll, copiar, campainha).
- Busca global (`Search`) no `zabot.db` e nas mensagens locais.
- Navegador interno (QtWebEngine) e visualizador de PDF (QtQuick.Pdf) originais habilitados
  (`App.webEngine`/`App.pdfViewer` = `true`); ponte `Browsers` sintetiza mouse/teclado/texto,
  roteia pedidos do agente até o `BrowserView` (abrindo o painel se preciso), converte
  capturas de tela e resolve arquivos de upload presos à pasta de trabalho.
- Servidor MCP-over-ACP no `AcpClient` (`mcp/message`, `server/discover`, `tools/list`,
  `tools/call`, respostas com `resultType`/`_meta`/imagens) expondo ao agente as ferramentas
  do hub: `browser_navigate`, `browser_snapshot`, `browser_act`, `browser_evaluate` no chat
  (testado ponta a ponta com Claude real navegando e lendo uma página) e Ferramentas de
  canal (`room_handoff`, `mail_send`, `mail_reply`, `mail_inbox`, `file_share`, `file_list`,
  `file_fetch`) nas salas.
- OAuth dos conectores: descoberta de `oauth-protected-resource` + authorization server,
  registro dinâmico de cliente (DCR), PKCE S256, servidor local de callback
  (`127.0.0.1:47821/callback`), troca de token, refresh automático e persistência dos
  segredos (`connectors/secrets.json`, 0600).
- Login de contas pelo app (`Setup.login`): executa o comando de login do agente (ex.:
  `claude auth login`), captura a URL, envia o código digitado e verifica as credenciais.
- Uso (`Usage`): contas Claude consultadas em `api.anthropic.com/api/oauth/usage`
  (janelas 5 h/semana/Sonnet/Opus, plano, reset), contas Codex em
  `chatgpt.com/backend-api/wham/usage` (janela primária/secundária, plano, e-mail),
  Copilot via `gh auth token` + `copilot_internal/user` (Chat/Completions/Premium, plano,
  reset) e Cursor lendo `state.vscdb` + chave do keyring (`secret-tool`), decriptando
  `cursor-safe-storage:v1:` (PBKDF2 + AES-128-CBC) e consultando
  `cursor.com/api/usage-summary` (Mensal/Auto/API, pedidos, sob demanda, plano, e-mail,
  reset); faixa "Usado" no rodapé da lista de agentes; detalhes de erro/logout por provedor.
- Canais WhatsApp/Telegram/Discord: protocolo JSON por linha dos sidecars Go do pacote
  (`{id, op, args}` / eventos / respostas), pareamento por QR ou token/telefone, aprovação e
  recusa de pareamento, contatos/grupos, envio/edição/reação/digitação/leitura/download,
  pausar/reconectar/desconectar, orquestrador do canal, link de chat do Telegram e
  roteamento de mensagens recebidas para o agente ACP com resposta pelo sidecar. Guarda
  evita subir sidecar junto do app original; números e configurações em
  `channels/<canal>.json` e `connectors/clone-state.json`.
- Orquestrador de canal com o enquadramento original (responder rápido, delegar com
  `message_agent` a UM colega, ferramentas `whatsapp_read`/`whatsapp_act` para o WhatsApp,
  nunca o navegador) e ferramentas MCP do canal (`whatsapp_read`, `whatsapp_act`,
  `message_agent`, `list_teammates`) na sessão ACP do orquestrador; `pause` encerra o
  processo do sidecar. Testado ponta a ponta com sidecar falso de WhatsApp (mensagem
  recebida → digitação → agente orquestrador real → resposta citada pelo canal) e com o
  sidecar Go real em diretório temporário (hello, QR real do `link`, e ops
  contacts/chats/history/groups/group_info/send/react/delete/edit/typing/lookup/start/read
  validadas até o erro de sessão não conectada).
- Canais (`Rooms`) avançados: estados `active`/`stopped`/`archived`, turno e dono da tarefa,
  handoffs com limite (`maxHandoffs`), fila na ordem dos `@menções` do dono, estados dos
  membros (trabalhando/na fila/espera você/falhou), resposta citada (`reply`), entradas de
  mensagem/handoff/mail/file, manifesto de arquivos (dono, destinatários, tipo, tamanho,
  SHA-256) + pasta e limite de tamanho, ferramentas MCP `room_*`/`mail_*`/`file_*` com
  prompt de canal, rodízio real entre agentes via ACP (testado entre dois agentes com
  passagem de volta ao dono) e retomada de turno parado.
- Rotinas com agenda `cron` (5 campos) além dos tipos simples, pré-verificação (`precheck`
  argv; saída diferente de zero registra `skipped_precheck`) e disparo por evento
  (`events` = nº de triggers, avaliação de filtros source/kind/equals/contains/match).
- Turnos em segundo plano: uma sessão ACP por (`botId`, `topicId`) preservando streaming,
  ferramentas e aprovação ao trocar de tópico/agente; `Activity` lista todos os turnos
  ativos e permite interromper por tópico; conclusão atualiza mensagens/DB/lista mesmo em
  tópico não aberto.
- Atualizador (`Updates`): verificação automática ao abrir e a cada 6 h; compara a versão
  instalada com o candidato do APT (`apt-cache policy zabot`, lista oficial
  `updates.flabot.app/zabot/apt`), aplica com elevação (`pkexec apt-get install -y
  --only-upgrade zabot`) quando instalado em `/opt/zabot`, reinicia quando os bots
  terminam (ou à força), cancela o reinício agendado e detecta rollback por
  `update-rollback.json`. Em build de desenvolvimento a atualização aparece como
  disponível/oferecida, sem aplicar por conta própria.
- `startup.qml` reconstruído (splash com marca e detalhe de carregamento) e exibido por
  ~120 ms antes da janela principal.

## Verificação das pendências (2026-12-18)

- Repositório principal: `AlexandreZanata/Zabot` (público) é a base do agente
  orquestrador enterprise para devs (visual do Zabot, referência no cliente OpenCode
  nativo); os artefatos de engenharia reversa (doc de análise e script de extração)
  foram retirados da árvore e ficam só no histórico git. O `AlexandreZanata/ZaturoBot`
  fica privado como preservação: Rust antigo na branch `arquivo/rust-legado-2026` e na
  tag `pre-zabot-2026-12-18` (`542b62b`), mais um snapshot desta base.

- WhatsApp isolado: sidecar falso (`ZABOT_TEST_SIDECAR_PROGRAM`) + contato permitido
  semeado exercitou, no app, hello/start, roteamento de mensagem recebida para o agente
  ACP com digitação e resposta citada pelo canal, e todas as chamadas
  `whatsapp_read`/`whatsapp_act` (contacts com resolução de nome → send, chats, history,
  react). Depois, pareamento real pelo fluxo do app (`link` QR com o sidecar Go real em
  diretório de teste separado, QR renderizado pelo hook `ZABOT_TEST_LINK_WHATSAPP` e
  escaneado pelo dono): o app gravou o número em `channels/whatsapp.json`, subiu online e
  o envio real de texto e arquivo para o próprio número retornou ids reais presentes no
  `history`. A sessão original em `~/.local/share/zabot` não foi tocada.
- Download do sidecar: contrato recuperado do binário com `redress types`
  (`handlers.downloadArgs{ID, Dir}`; ambos obrigatórios) e exposto como
  `whatsapp_act action download` (dir padrão = pasta de trabalho do bot). Validado com o
  sidecar falso (op `{id, dir}` → arquivo na pasta do bot) e com o sidecar real: args
  corretos passam da validação; mídia apenas enviada pelo próprio sidecar retorna
  "arquivo não está mais disponível" (o store não retém os bytes de saída), enquanto uma
  foto recebida (enviada pelo dono do celular para si mesmo) foi baixada de fato
  (JPEG de 211.853 bytes gravado na pasta de trabalho do bot).
- Atualizador: além da simulação (`ZABOT_TEST_UPDATE_*`), o caminho real com ferramentas
  do sistema foi exercitado em sandbox: repositório local com um `.deb` zabot 0.6.5-1,
  `apt-get update`/`apt-cache policy` reais mostrando Installed 0.6.4-1 → Candidate
  0.6.5-1, download real via `apt-get download` e instalação real via
  `dpkg --root=<sandbox> -i` ("Unpacking zabot (0.6.5-1) over (0.6.4-1)"); o dpkg do sistema
  permaneceu em 0.6.4-1. Pelo app, o fluxo completou o download (via programa substituto do
  pkexec que executa apt-get/dpkg reais na sandbox) → ready → restart. O `pkexec apt-get`
  contra o sistema continua não executado (exige elevação gráfica/root e aplicaria a
  versão de teste no dpkg real); em build de desenvolvimento nada é aplicado por conta
  própria.
- Ferramentas do hub: todas testadas com agente Claude real — `ask_user` (cartão +
  escolha entregue ao agente), `propose_routine` (rotina cron criada ao aceitar),
  `request_app` (cartão `connect_app`/whatsapp), `attach_file` (blob + `ev_blobs` +
  cartão na resposta), `list_teammates`, `message_agent` (relay asked/received entre dois
  bots), `find_tools`/`call_tool` (GitHub real: 28 ferramentas, `get_me`) e
  `whatsapp_read`/`whatsapp_act` (sidecar falso). No orquestrador de canal, o roteamento e
  o prompt foram exercitados; `message_agent`/`whatsapp_*` do canal usam os mesmos
  handlers validados no chat.
- Anexos e pré-visualização: fluxo de blob/`files` validado no teste do `attach_file`;
  a pré-visualização segue os kinds do QML original com corte em 512 KiB.
