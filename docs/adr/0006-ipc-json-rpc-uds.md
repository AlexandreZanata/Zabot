---
id: ADR-0006
titulo: IPC JSON-RPC 2.0 sobre socket Unix
status: aceito
data: 2026-12-18
relacionados: [ADR-0001, core-rpc]
substitui: null
---

# ADR-0006 — IPC JSON-RPC 2.0 sobre socket Unix

## Contexto
- UI, CLI e editores precisam falar com o `zabotd` com streaming de alta frequência (deltas de token), eventos com retomada por `seq` e requisições reversas (ferramentas `browser_*` atendidas pela UI).
- O `AcpClient` já implementa a moldura JSON-RPC 2.0 NDJSON.

## Decisão
1. **Transporte:** socket Unix em `$XDG_RUNTIME_DIR/zabot-orq/core.sock` (diretório 0700), autenticado por `SO_PEERCRED` (mesmo uid).
2. **Moldura:** JSON-RPC 2.0, uma mensagem por linha (NDJSON), UTF-8, máximo de 16 MiB; código de moldura compartilhado com o ACP (`src/common/protocol/`).
3. **Protocolo** especificado em `docs/protocolo/core-rpc.md`, com JSON Schema. Versionamento semântico no handshake `core/hello`.
4. **D-Bus** só para integrações do desktop (notificações, Secret Service, systemd, login1).
5. **Remoto (F3):** encaminhamento do socket por SSH (`ssh -L`), sem abrir TCP.

## Consequências
- **Ganhos:** depurável (`socat`, `jq`), mesmo stack do ACP, clientes fora do Qt (CLI, editores, scripts).
- **Custos:** schema e versionamento mantidos à mão; sem geração automática de stubs no início.

## Alternativas consideradas
| Alternativa | Por que não |
|---|---|
| D-Bus | Ruim para streaming, payloads grandes e evolução de schema |
| Qt Remote Objects | Sincroniza `Q_PROPERTY` de graça, mas prende o protocolo ao Qt e tem versionamento frágil |
| gRPC | Toolchain pesado para IPC local; reavaliar só para remoto |
| HTTP + SSE em TCP (como o OpenCode) | Exige autenticação de rede; pode vir como ponte na F3 |

## Verificação
- AC-F2-03: suíte de contrato valida cada mensagem contra `core-rpc.schema.json`.
