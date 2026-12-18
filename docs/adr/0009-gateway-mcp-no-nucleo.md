---
id: ADR-0009
titulo: Gateway MCP no núcleo
status: aceito
data: 2026-12-18
relacionados: [ADR-0005, arq-agentes-nativos, arq-seguranca, hub-tools]
substitui: null
---

# ADR-0009 — Gateway MCP no núcleo

## Contexto
- Hoje os conectores MCP vão no `session/new.mcpServers` de cada sessão. Com servidores stdio, cada agente sobe seus próprios processos, o que deixa o início de sessão lento e espalha credenciais.
- O hub já faz proxy com `find_tools`/`call_tool` e cache de `tools/list` (`ChatViewModel::m_mcpToolCache`).

## Decisão
1. O agente recebe **um** servidor MCP: o `hub`. MCP-over-ACP quando o agente suporta; senão `zabot-hub-bridge` (stdio → `hub.sock` com token do principal).
2. Os conectores ficam **quentes no `zabotd`**, com conexões persistentes, `tools/list` em cache e hash fixado (`po_tool_definitions`). São expostos por `find_tools`/`call_tool`.
3. **Ferramentas promovidas** (as mais usadas por bot) aparecem direto no `tools/list` do hub.
4. Toda chamada passa pelo `PolicyEngine` e pela auditoria. Credenciais nunca vão para o processo do agente.

## Consequências
- **Ganhos:** `session/new` mais rápido; menos processos; política, auditoria e segredos centralizados; SLO-01 alcançável.
- **Custos:** o agente não vê os conectores como ferramentas de primeira classe, o que custa uma chamada a `find_tools` (mitigada pelas promovidas). O `zabotd` vira ponto único de falha dos conectores (mitigado por watchdog e reinício).

## Alternativas consideradas
| Alternativa | Por que não |
|---|---|
| Conectores direto no `session/new` (atual) | Início de sessão lento, credenciais no processo do agente, política espalhada |
| Só `zabot-hub-bridge` | Um processo a mais por sessão; MCP-over-ACP é mais rápido quando suportado |

## Verificação
- AC-F1-06 (SLO-01) e teste de que o processo do agente não recebe variáveis de credencial de conectores.
