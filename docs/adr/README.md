# Registros de decisão de arquitetura (ADR)

Uma decisão por arquivo, numerada e **imutável depois de aceita**. Para mudar uma decisão, crie um ADR novo que a substitua e marque o antigo como `substituido`.

| ADR | Título | Status | Data |
|---|---|---|---|
| [0001](0001-separar-ui-e-zabotd.md) | Separar UI e núcleo (`zabotd`) em dois passos | aceito | 2026-12-18 |
| [0002](0002-identidade-tecnica-e-dados.md) | Identidade técnica própria e importação somente leitura do 0.6.x | aceito (identificador proposto) | 2026-12-18 |
| [0003](0003-sandbox-padrao-e-distribuicao.md) | Sandbox obrigatória por padrão; deb e RPM oficiais | aceito | 2026-12-18 |
| [0004](0004-somente-agentes-nativos.md) | Somente agentes nativos via ACP | aceito | 2026-12-18 |
| [0005](0005-rodizio-e-interacao-rapida.md) | Rodízio e interação rápida entre agentes | aceito | 2026-12-18 |
| [0006](0006-ipc-json-rpc-uds.md) | IPC JSON-RPC 2.0 sobre socket Unix | aceito | 2026-12-18 |
| [0007](0007-sqlite-escritor-unico.md) | SQLite com escritor único, outbox e migrações por módulo | aceito | 2026-12-18 |
| [0008](0008-worktree-por-tarefa.md) | Worktree git por tarefa, checkpoints e merge CAS | aceito | 2026-12-18 |
| [0009](0009-gateway-mcp-no-nucleo.md) | Gateway MCP no núcleo | aceito | 2026-12-18 |

Modelo: [0000-modelo.md](0000-modelo.md). Status possíveis: `proposto`, `aceito`, `substituido`, `rejeitado`.
