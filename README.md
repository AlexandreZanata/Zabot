# Zabot — agente orquestrador enterprise para Linux

**Agente orquestrador de programação enterprise voltado para desenvolvedores**, nativo
para Linux, em C++/Qt 6. A base visual e funcional vem do aplicativo **zabot 0.6.4-1**
(`Agentes de IA no seu computador`, `https://flabot.app`): os **140 arquivos QML/JS**
(26.801 linhas) em `ui/qml/`, ícones, logos, avatares, conectores, catálogo e temas em
`ui/assets/`, e o backend C++/Qt 6 dos 28 singletons consumidos pelo QML, com
persistência em `~/.local/share/zabot`. Essa base é o ponto de partida do projeto; sobre
ela será construído o orquestrador, usando como referência o novo cliente do OpenCode
reconstruído como app nativo e mantendo o visual do Zabot.

## Estrutura do repositório

- `src/` — backend C++/Qt 6 (`src/main.cpp`, `src/core/`): agentes ACP, chat, salas,
  canais (WhatsApp/Telegram/Discord via sidecars), rotinas, conectores MCP, navegador
  interno, uso de provedores, atualizador APT e terminal.
- `ui/` — interface QML (`ui/qml/`, módulo `Zabot`), assets e conectores.
- `docs/` — `arquitetura.md` (estrutura, singletons, modelos e dados) e `status.md`
  (o que está implementado e as limitações de verificação restantes).
- `CMakeLists.txt` — build Qt 6.

Repo privado de preservação: `AlexandreZanata/ZaturoBot` (código Rust legado em
`arquivo/rust-legado-2026`/tag `pre-zabot-2026-12-18` e snapshot desta base).

## Compilar e executar

```bash
# Qt 6.8.3 com os módulos usados pelo app (WebEngine, PDF, WebChannel, Positioning)
aqt install-qt linux desktop 6.8.3 linux_gcc_64 \
    -m qtwebengine qtpdf qtwebchannel qtpositioning -O /tmp/opencode/Qt

cmake -S . -B build -DCMAKE_PREFIX_PATH=/tmp/opencode/Qt/6.8.3/gcc_64 -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
./build/zabot
```

Variáveis úteis:

- `ZABOT_DATA_DIR` — diretório de dados (padrão `~/.local/share/zabot`).
- `ZABOT_SMOKE_TEST=1` — abre a janela e encerra após 1,5 s (teste de fumaça).
- `ZABOT_TEST_PROMPT`, `ZABOT_TEST_AUTOAPPROVE`, `ZABOT_TEST_QUIT_MS` — ganchos de
  verificação para enviar um prompt ao agente aberto, aprovar pedidos automaticamente e
  encerrar após N ms.

Teste rápido sem tela:

```bash
ZABOT_SMOKE_TEST=1 QT_QPA_PLATFORM=offscreen ./build/zabot
```

## Documentação

- [`docs/arquitetura.md`](docs/arquitetura.md) — estrutura do projeto, singletons, modelos,
  provedores de imagem e dados.
- [`docs/status.md`](docs/status.md) — o que está implementado, o que foi verificado e as
  limitações restantes.

## Aviso

A base visual/estrutural referência o app zabot original, cujas marcas e recursos
pertencem aos seus autores. O código deste repositório é a base inicial do novo projeto.
