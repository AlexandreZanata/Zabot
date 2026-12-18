# Status da reconstrução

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
  (`App.webEngine`/`App.pdfViewer` = `true`); ponte `Browsers` sintetiza mouse/teclado/texto.
- OAuth dos conectores: descoberta de `oauth-protected-resource` + authorization server,
  registro dinâmico de cliente (DCR), PKCE S256, servidor local de callback
  (`127.0.0.1:47821/callback`), troca de token, refresh automático e persistência dos
  segredos (`connectors/secrets.json`, 0600).
- Login de contas pelo app (`Setup.login`): executa o comando de login do agente (ex.:
  `claude auth login`), captura a URL, envia o código digitado e verifica as credenciais.
- Uso (`Usage`): contas Claude consultadas em `api.anthropic.com/api/oauth/usage`
  (janelas 5 h/semana/Sonnet/Opus, plano, reset) e contas Codex em
  `chatgpt.com/backend-api/wham/usage` (janela primária/secundária, plano, e-mail);
  faixa "Usado" no rodapé da lista de agentes; demais provedores aparecem com "--".
- Canais WhatsApp/Telegram/Discord: `present`/`available` refletem os sidecars do pacote e
  os números existentes em `channels/<canal>.json` são exibidos (estado, nome, telefone);
  iniciar novos pareamentos/mensagens pelos sidecars ainda não é feito pelo clone.
- Rotinas com agenda `cron` (5 campos) além dos tipos simples.

## Pendências para paridade total

- Sidecars de canais WhatsApp/Telegram/Discord: o clone lê a configuração e mostra os
  números existentes, mas não fala o protocolo do hub com os binários Go (parear número,
  receber/enviar mensagens, grupos, canais do Discord/Telegram).
- `Usage` dos provedores Copilot/Cursor/Gemini/OpenCode aparece como "Uso indisponível"
  (`--`); Claude e Codex consultam as APIs reais.
- Execução completa das ferramentas do navegador interno pelo agente (bridge
  `Browsers` ↔ hub) — o navegador manual funciona; chamadas do agente não são roteadas
  pelo hub (inexistente no clone).
- `startup.qml` original (tela de abertura) não estava no bundle extraível.
- Atualizador APT/rolling back do app (`Updates` apenas informa que o build está em dia).
- Disparos de rotina por evento (triggers) e pré-verificação (precheck) — a agenda por
  horário/cron e a execução manual funcionam.
- Turnos continuam só no tópico aberto: trocar de tópico/agente cancela o turno em
  andamento (o original mantém o turno rodando em segundo plano).
- Canais (`Rooms`): mensagens/handoff/mail/arquivos e turnos entre vários agentes são
  simplificados (dono da tarefa responde; sem rodízio/mail/anexos).
- Anexos de arquivos do agente (`files`/blobs) e pré-visualização de binários grandes
  ficam simplificados.
