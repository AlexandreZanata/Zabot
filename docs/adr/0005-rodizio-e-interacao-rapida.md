---
id: ADR-0005
titulo: Rodízio e interação rápida entre agentes
status: aceito
data: 2026-12-18
relacionados: [arq-agentes-nativos, ADR-0004, ADR-0009, INV-10, SLO-01, SLO-02, SLO-03, SLO-04]
substitui: null
---

# ADR-0005 — Rodízio e interação rápida entre agentes

## Contexto
- Diretriz do produto: **rotatividade** entre agentes e **interação extremamente rápida** entre eles.
- Hoje cada sessão nasce sob demanda: spawn do CLI + `initialize` + `session/new`, mais os servidores MCP de cada agente. `Chat.warm()` é stub (`src/core/Chat.cpp:1945`).
- As entregas entre agentes são ad hoc (`deliverToOrigin`, `flushDeliveries`).
- O rodízio em salas existe (fila por @menções, `maxHandoffs` = 8), mas não há roteamento por cota, latência ou diversidade.

## Decisão
1. **AgentPool** mantém sessões ACP quentes por `(agente, conta, perfil de sandbox)`, com pré-aquecimento:
   - ao abrir o bot;
   - ao planejar tarefas;
   - para os membros ativos e os próximos do rodízio;
   - antes de rotinas;
   - na retomada.
   Limites: `quentes_max`, TTL de ociosidade, PSI de memória, cota.
2. **AgentBus** entrega mensagens entre agentes **por push**, em memória, com fila por destinatário e dedupe por `id`. Esperas são orientadas a evento (INV-10).
3. **Handoff compacto:** resumo + próximo passo + referências + delta desde `read_seq`, em vez da transcrição.
4. **AgentRouter:** candidatos → filtros (saúde, cota, capacidade, diversidade) → afinidade → pontuação (`rodizio`, `menor_carga`, `mais_rapido`, `cota`, `custo`) → quente vence frio → failover.
5. **Políticas de turno em salas:** `dono` (atual), `rodizio`, `pipeline`, `livre`.
6. **Metas medidas:** SLO-01 a SLO-04 em `te_handoffs`, com gate no CI usando o ACP falso.

## Consequências
- **Ganhos:** a coordenação fica em milissegundos; o tempo restante é o do modelo. A cota é distribuída entre contas e fornecedores, e a revisão cruzada sai automática.
- **Custos:**
  - memória dos processos quentes;
  - complexidade de pool, barramento e roteador;
  - a afinidade impede trocar de agente no meio de uma tarefa (exceto failover).

## Alternativas consideradas
| Alternativa | Por que não |
|---|---|
| Spawn por mensagem | Segundos por handoff; inviável para conversa entre agentes |
| Uma sessão por agente compartilhada entre tarefas | Quebra isolamento (ADR-0003) e contamina contexto |
| Polling de estado (`task_status` em laço) | Latência e tokens desperdiçados; viola INV-10 |
| Transcrição completa no handoff | Mais tokens, TTFT maior e custo maior |

## Verificação
- AC-F1-06: SLO-01 a SLO-04 no CI com o ACP falso.
- AC-F1-07: rodízio por cota e failover com conta "esgotada" simulada.
