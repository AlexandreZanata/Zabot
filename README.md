# Zabot — reconstrução em C++/Qt 6

Reconstrução do aplicativo **zabot 0.6.4-1** (`Agentes de IA no seu computador`,
`https://flabot.app`) instalado em `/opt/zabot`, feita com engenharia reversa do binário
`/opt/zabot/usr/bin/zabot-desktop` e guiada pela skill
[REA_Skill](https://github.com/smartworldarafath/REA_Skill).

- Interface: os **140 arquivos QML/JS originais** (26.801 linhas) recuperados do binário,
  sem alterações, em `ui/qml/`, mais ícones, logos, avatares, conectores, catálogo e temas
  em `ui/assets/`.
- Backend: reimplementação em **C++/Qt 6** dos 28 singletons consumidos pelo QML, com
  persistência compatível com os dados do app original (`~/.local/share/zabot`).

## Objetivo atual — agente orquestrador enterprise

Este repositório (`AlexandreZanata/ZaturoBot`, privado) passa a ser o principal do projeto.
A base visual e funcional é a do Zabot reconstruído acima; o objetivo é construir um
**agente orquestrador de programação enterprise voltado para desenvolvedores**, nativo para
Linux, usando como referência o novo cliente do OpenCode reconstruído como app nativo e
mantendo o visual do Zabot.

Preservação: o código Rust anterior do ZaturoBot foi mantido na branch
`arquivo/rust-legado-2026` e na tag `pre-zabot-2026-12-18` (estado `542b62b`, 2026-11-18);
as demais branches históricas do repo foram mantidas.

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

- [`docs/engenharia-reversa.md`](docs/engenharia-reversa.md) — como o binário foi analisado,
  offsets, formatos e evidências da extração.
- [`docs/arquitetura.md`](docs/arquitetura.md) — estrutura do projeto, singletons, modelos,
  provedores de imagem e dados.
- [`docs/status.md`](docs/status.md) — o que está fiel ao original, o que foi implementado
  e o que falta para paridade total.

## Reproduzir a extração

```bash
python3 tools/extract_resources.py /opt/zabot/usr/bin/zabot-desktop .
```

Requer Python 3 com `zstandard`. Os offsets são específicos da versão 0.6.4-1 e validados
pelo script.

## Aviso

Projeto de recuperação para uso pessoal do dono do software/alvo, conforme a autorização
da skill REA (`rea-owner-authorization`). O app original, suas marcas e seus recursos
pertencem aos seus autores.
