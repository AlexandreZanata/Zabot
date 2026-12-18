# Status da reconstrução

## Recuperado do binário 0.6.4-1 (fiel ao original)

- 140 arquivos QML/JS (26.801 linhas) com a árvore original do módulo `Zabot`.
- 92 SVGs: 30 logos, 7 avatares e 55 ícones de interface (+ `allow-folder.svg` recriado).
- 13 manifestos de conectores, catálogo da loja (7 agentes, 6 habilidades), 2 páginas HTML
  de login, índice de logos de provedores, temas embutidos escuro/claro.
- Contrato `zabot_ui_qt.qmltypes` e superfície completa de propriedades/métodos/sinais dos
  28 singletons usados pelo QML (extraída por análise das referências no QML + RTTI/strings).
- Esquema do banco SQLite (`zabot.db`) e formato dos arquivos do agente (`bots/<id>.json`).
- Provedores de imagem `image://icon` e `image://avatar` com a mesma URL e os mesmos SVGs.

## Implementado em C++/Qt 6 neste build

- Shell principal (`Main.qml`) com trilho, lista de agentes, abas, painel e configurações.
- Aparência completa: temas embutidos + arquivos em `themes/`, contraste alto, escala de
  texto, movimento reduzido, idioma, persistência.
- `Ui` com `ui-state.json` (restaura área/bot/painéis), `navigate`.
- Agentes: leitura/gravação de `bots/*.json`, lista com busca/ordenação/filtros, criação,
  edição, duplicação, exclusão (lixeira), fixar/silenciar/ocultar/não lido, exportação,
  pasta de trabalho, catálogo de 15 provedores com detecção por PATH/runtime, confiança,
  ativar/desativar, modelos e esforço, escolha padrão, `probe`.
- Chat: leitura de tópicos/mensagens do `zabot.db`, agrupamento por dia, markdown em blocos,
  cartões de pergunta (responder/pular), fixar mensagens, abas/tópicos, rascunho, fila,
  busca na conversa, overlay local para mensagens novas (`local-chat.json`).
- Markdown: blocos (títulos, prosa, código, citação/callout, tabela, regra, imagem, detalhes,
  notas de rodapé, matemática, mermaid), HTML inline, texto plano, realce de sintaxe
  (incluindo diff), política de imagens e URLs.
- Loja: catálogo real, instalação de habilidades na biblioteca, criação a partir de modelo.
- Conhecimento: instruções, notas e habilidades por agente (`knowledge.json`).
- Rotinas: CRUD local por agente, agenda, ativar/desativar, comando para scripts, uso.
- Conectores: catálogo real com todos os manifestos, estado connect/enable/access/agents,
  conectores personalizados, cópia/abertura de links; login OAuth/CLI sinaliza indisponível.
- Canais: criação/listagem/histórico local de canais; busca global no SQLite; configurações,
  notificações, privacidade e exportação de agente.
- Runtimes: lista e detecção de Ollama/LM Studio via TCP local; instalação sinaliza
  indisponível.

## Pendências para paridade total com o original

O binário original tem ~15 MB de `.text` C++ (motor de execução de agentes via ACP, hub
HTTP local, gateway de ferramentas, sandbox, aprovações, orquestração de canais, eventos
SQLite/FTS, workspaces git, criptografia/chaveiro, instalador de runtimes, updater APT,
sidecars Go de WhatsApp/Telegram/Discord, WebEngine interno). Este build cobre a camada de
apresentação completa e a persistência/gestão principal, mas ainda **não** executa agentes
de verdade nem integra os sidecars/hub:

- Execução de turnos com agentes ACP (Claude Code, Codex, Gemini, OpenCode etc.) — hoje o
  envio grava a mensagem localmente e responde com um aviso de runtime ausente.
- Hub HTTP local, `hub_bridge`, gateway ACP e streaming de ferramentas/pensamento.
- Aprovação de ferramentas em tempo real (`Approvals`), canais (`Rooms`) com rodízio de
  agentes, memórias automáticas, rotinas agendadas (`runNow`), terminais PTY reais.
- Navegador interno (QtWebEngine), visualizador de PDF, login OAuth/CLI dos conectores,
  contas de provedores, instalação/atualização de runtimes e updater.
- `startup.qml` original (tela de abertura) — não estava no bundle extraível; o app abre
  direto no `Main.qml`.
- Sidecars de WhatsApp/Telegram/Discord e seus protocolos.

Essas pendências estão isoladas nos singletons correspondentes e podem ser substituídas
incrementalmente mantendo o QML recuperado intacto.
