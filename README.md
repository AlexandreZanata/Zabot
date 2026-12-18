# Zabot — orquestrador de programação enterprise para Linux

**Orquestrador de programação enterprise voltado para desenvolvedores**, nativo para Linux, em C++17/Qt 6.8.3 + QML.
O Zabot não tem loop de LLM próprio: ele orquestra **agentes nativos** (Claude Code, Codex, Gemini CLI, OpenCode, Cursor,
Copilot, Qwen e outros) via **ACP**, com **rodízio** entre eles e **interação agente↔agente em milissegundos**.
Cada tarefa roda num worktree git próprio, dentro de uma sandbox.

A base visual e funcional vem do aplicativo **zabot 0.6.4-1**: os **140 arquivos QML/JS** (26.801 linhas) em `ui/qml/`,
ícones, logos, avatares, conectores, catálogo e temas em `ui/assets/`, e o backend C++/Qt 6 dos 28 objetos consumidos pelo QML.
A referência de arquitetura e UX é o novo cliente do OpenCode reconstruído como app nativo, mantendo o visual do Zabot.

## Arquitetura em uma frase

Um núcleo por usuário (`zabotd`, sob systemd --user) coordena agentes nativos com **pool de sessões quentes**,
**barramento por push** e **roteador de rodízio**. A UI QML original vira cliente fino via JSON-RPC sobre socket Unix.
Persistência em SQLite com escritor único e eventos; segurança por sandbox de kernel e políticas em camadas.
Chega-se lá em fases: F0 fundação → F1 MVP do orquestrador → F2 `zabotd` → F3 enterprise.

## Documentação (AI-first)

| Comece por | Para |
|---|---|
| [`AGENTS.md`](AGENTS.md) | Regras, roteamento de contexto, comandos e definição de pronto (para agentes de IA e pessoas) |
| [`docs/ai/manifest.yaml`](docs/ai/manifest.yaml) | Constantes do produto: identidade, caminhos, binários, metas de latência, decisões |
| [`docs/arquitetura/visao-geral.md`](docs/arquitetura/visao-geral.md) | Processos e quem fala com quem |
| [`docs/arquitetura/agentes-nativos-e-rotatividade.md`](docs/arquitetura/agentes-nativos-e-rotatividade.md) | Pool quente, barramento, rodízio e metas de latência |
| [`docs/adr/`](docs/adr/README.md) | Decisões aceitas |
| [`docs/plano/fases.md`](docs/plano/fases.md) | Plano e critérios de aceite |
| [`docs/baseline/estado-atual.md`](docs/baseline/estado-atual.md) e [`docs/status.md`](docs/status.md) | Como o código está hoje e o que foi verificado |
| [`llms.txt`](llms.txt) | Índice para LLMs |

## Estrutura do repositório

- `src/`: backend C++/Qt 6 (`src/main.cpp`, `src/core/`), com agentes ACP, chat, salas, canais (WhatsApp/Telegram/Discord via sidecars), rotinas, conectores MCP, navegador interno, uso de provedores, atualizador APT e terminal. Hoje é monolítico; o mapa de migração está em `docs/ai/modulos.yaml`.
- `ui/`: interface QML (`ui/qml/`, módulo `Zabot`, **congelada**), assets e conectores.
- `docs/`: arquitetura-alvo, protocolos com JSON Schema, ADRs, plano, catálogos legíveis por máquina e playbooks.
- `CMakeLists.txt`: build Qt 6.

Repo privado de preservação: `AlexandreZanata/ZaturoBot` (código Rust legado em `arquivo/rust-legado-2026`/tag `pre-zabot-2026-12-18` e snapshot desta base).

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

- `ZABOT_DATA_DIR`: diretório de dados (padrão atual `~/.local/share/zabot`; muda para o diretório próprio na F0, ver ADR-0002). Use sempre um diretório temporário em testes.
- `ZABOT_SMOKE_TEST=1`: abre a janela e encerra após 1,5 s (teste de fumaça).
- `ZABOT_TEST_PROMPT`, `ZABOT_TEST_AUTOAPPROVE`, `ZABOT_TEST_QUIT_MS`: ganchos de verificação para enviar um prompt ao agente aberto, aprovar pedidos automaticamente e encerrar após N ms.

Teste rápido sem tela:

```bash
ZABOT_DATA_DIR="$(mktemp -d)" ZABOT_SMOKE_TEST=1 QT_QPA_PLATFORM=offscreen ./build/zabot
```

## Aviso

A base visual/estrutural referencia o app zabot original, cujas marcas e recursos pertencem aos seus autores. O código deste
repositório é a base inicial do novo projeto.
