---
id: ADR-0002
titulo: Identidade técnica própria e importação somente leitura do 0.6.x
status: aceito
data: 2026-12-18
relacionados: [arq-persistencia, arq-linux, INV-12]
substitui: null
---

# ADR-0002 — Identidade técnica própria e importação somente leitura do 0.6.x

## Contexto
- O app zabot 0.6.x pode estar instalado na mesma máquina, com:
  - pacote `zabot` em `/opt/zabot` e `zabot.desktop`;
  - repositório APT com unattended-upgrades na origem `zabot`;
  - dados em `~/.local/share/zabot`.
- A base atual lê e escreve nesse mesmo diretório e no mesmo `zabot.db`, com proteções ad hoc (`connectors/clone-state.json`, `local-chat.json`, guarda contra subir sidecar junto do app original).
- Dois apps migrando e escrevendo o mesmo banco é receita de corrupção lógica. Um pacote nosso chamado `zabot` colidiria no APT.
- `src/core/Bots.cpp` procura o Node em `/opt/zabot/node/bin/node`.

## Decisão
1. O produto novo tem **identidade técnica própria**, definida em um único lugar: `docs/ai/manifest.yaml` → `identidade`. Valor **confirmado** em 2026-12-18: `zabot-orq`, app id `io.github.alexandrezanata.Zabot`.
2. O diretório de dados próprio (`~/.local/share/zabot-orq`) mantém o **mesmo formato por módulos** do `zabot.db` (`ev_migrations`).
3. `zabotctl import-legacy` importa do 0.6.x **somente leitura** (`mode=ro`), de forma idempotente. Nada é escrito no diretório legado (INV-12).
4. A F0 troca o padrão de `dataDir()` (`src/core/Util.h`) e o caminho do Node pelo valor do manifesto. `ZABOT_DATA_DIR` continua valendo.

## Consequências
- **Ganhos:** nenhum risco ao 0.6.x; esquema livre para evoluir (INV-11); pacotes sem colisão.
- **Custos e o que se perde:** os dois apps deixam de ver as mesmas conversas ao vivo; quem migra roda o importador.
- **Identificador:** `zabot-orq` confirmado em 2026-12-18. Trocá-lo depois exige um ADR novo que substitua este, com plano de migração de dados e pacote.

## Alternativas consideradas
| Alternativa | Por que não |
|---|---|
| Compartilhar `~/.local/share/zabot` | Escrita concorrente, migrações cruzadas, colisão de sidecars |
| Sucessor no lugar (mesmo pacote `zabot`) | Só faria sentido controlando o repositório APT do 0.6.x e aposentando o 0.6.x na máquina |

## Verificação
- AC-F0-05: importador testado com o diretório legado montado somente leitura.
- Grep no CI: nenhum caminho fixo `/opt/zabot/` nem `.local/share/zabot` em `src/` fora do importador (`src/core/store/legacy/`).
