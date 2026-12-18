---
id: arq-agentes-nativos
titulo: Agentes nativos, rodízio e interação rápida entre agentes
status: vigente
atualizado: 2026-12-18
relacionados: [ADR-0004, ADR-0005, ADR-0009, SLO-01, SLO-02, SLO-03, SLO-04, INV-01, INV-10]
---

# Agentes nativos, rodízio e interação rápida

Diretriz do produto: **sempre agentes nativos**, com **rodízio** entre eles e **interação agente↔agente extremamente rápida**. Este documento diz como.

## 1. Metas (SLO)

Medem só a **coordenação**; o tempo do modelo (TTFT) é do fornecedor e entra como sinal de roteamento.

| ID | Métrica | Alvo |
|---|---|---|
| SLO-01 | Sobrecarga do hub por chamada MCP (agente → `zabotd` → resposta, sem o trabalho da ferramenta) | p95 ≤ 5 ms |
| SLO-02 | Handoff quente: fim do turno de A, ou `message_agent`, até o `session/prompt` chegar a B ocioso e quente | p95 ≤ 50 ms |
| SLO-03 | Despacho de tarefa pronta com agente pré-aquecido: dependências ok → `session/prompt` | p95 ≤ 100 ms |
| SLO-04 | Fração de handoffs quentes durante um run ativo | ≥ 95% |

Verificação: o `fake-acp-agent` (latência de modelo zero) mede a sobrecarga pura no CI, com 1.000 iterações por meta. Produção grava `te_handoffs` (veja [persistência](persistencia.md)).

## 2. Agentes nativos (ADR-0004)

- **Catálogo [existe]:** 15 agentes em `src/core/Bots.cpp` (`claude-code`, `codex`, `gemini`, `opencode`, `cursor`, `copilot`, `cline`, `qwen`, `grok`, `kimi`, `devin`, `mistral`, `hermes`, `antigravity`, `freebuff`).
- **Execução [existe]:** runtime gerenciado (`runtimes/lock.json`, npm embutido) ou comando do PATH/`npx`. As variáveis de conta (`CLAUDE_CONFIG_DIR`, `CODEX_HOME`, `GEMINI_CLI_HOME`, `QWEN_HOME`) apontam para o diretório da conta.
- **Recursos nativos usados, em vez de reimplementados:** modos (`session/set_mode`), opções de modelo e esforço (`session/set_config_option`), planos (`plan`), retomada (`session/load`) e as ferramentas internas de cada agente (editar, shell, busca).
- **Capacidades:** o resultado de `initialize` fica em cache por agente e versão em `ag_profiles` (tabela existente). O roteador filtra por elas (`loadSession`, MCP-over-ACP, modos).
- **O orquestrador também é nativo:** a persona "Orquestrador" é um bot rodando, por exemplo, Claude Code em modo plano, cujo único poder de escrita são as ferramentas `task_*` do hub. O motor do `zabotd` é determinístico (fila, grafo, merge, políticas) e não pensa.

## 3. De onde vem a latência e quem a elimina

| Fonte | Quando | Mitigação | Módulo |
|---|---|---|---|
| Spawn do processo do agente (Node/binário) | Início de sessão | Pool quente; nunca no caminho crítico | `core/pool` |
| Handshake `initialize` | Início | Capacidades em cache (`ag_profiles`); o handshake corre durante o aquecimento | `core/acp` |
| `session/new` + servidores MCP do agente | Início de sessão | Gateway MCP: o agente só recebe o servidor `hub` (MCP-over-ACP, sem processo extra) | `core/hub` |
| `git worktree add` | Tarefa nova | Criação especulativa quando a tarefa é planejada, em paralelo ao spawn | `core/workspace` |
| Entrega entre agentes | Handoff | `AgentBus` em memória, push imediato | `core/bus` |
| Persistência | Todo evento | WAL com `synchronous=NORMAL` e commits agrupados; sem fsync por mensagem | `core/store` |
| Tamanho do prompt de handoff | Handoff | Delta desde `read_seq` + contexto por referência (blob/quadro/commit) | `core/bus`, `core/rooms` |
| TTFT do modelo | Todo turno | Fora do controle: medido por agente+modelo (média móvel) e usado no roteamento; sessões longas mantêm quente o cache de prompt do fornecedor | `core/router` |
| Render na UI | Streaming | Deltas agregados a cada 33 ms, modelo incremental | `ui/viewmodels` |

## 4. AgentPool: sessões quentes [planejado: F1]

Implementa o contrato existente `Chat.warm()` / `Chat.warming` (hoje stub em `src/core/Chat.cpp:1945`).

- **Chave do pool:** `(agente, conta, perfil de sandbox)`. O perfil inclui o worktree, porque o bwrap monta o worktree no spawn.
- **Várias sessões por processo:** o ACP permite vários `session/new` numa conexão. O Zabot só reaproveita um processo entre sessões com o **mesmo perfil de sandbox** (ex.: revisores somente leitura no worktree de integração). Fora isso, um processo por tarefa.

```mermaid
stateDiagram-v2
  [*] --> spawning
  spawning --> initialized: initialize ok (capacidades em ag_profiles)
  initialized --> ready: session/new (cwd = worktree, mcp = hub)
  ready --> busy: session/prompt
  busy --> ready: fim do turno
  ready --> evicted: ociosidade > TTL · pressão de memória · conta sem cota
  initialized --> evicted
  busy --> failed: crash ou erro
  failed --> [*]
  evicted --> [*]
```

**Gatilhos de pré-aquecimento:**
1. O usuário abre um bot na UI → `Chat.warm()`.
2. `task_create` com dependências pendentes → cria o worktree e aquece o agente escolhido enquanto espera.
3. Sala ou run ativo → membros mantidos quentes; no rodízio, os próximos 1–2 da fila são aquecidos.
4. Rotina agendada → aquece alguns segundos antes de `next_fire_ms` (`bt_routines`).
5. Retomada após restart → reaquece tarefas `interrupted` com `auto_resume`.

**Limites (configuráveis em `[pool]`):**
- `quentes_max` (padrão 6) e `ociosidade_s` (padrão 600).
- Expulsão LRU quando a pressão de memória (`/proc/pressure/memory`, `some avg10`) passa de 20%.
- Nunca aquece conta sem cota (`Usage`).

## 5. AgentBus: entrega por push [planejado: F1]

Barramento em memória no `zabotd`. Substitui a entrega ad hoc de hoje (`ChatViewModel::deliverToOrigin`, `flushDeliveries`).

**Envelope:**

```json
{
  "id": "01JFZ8Q7R5W3K2M9N4P6T8V0XY",
  "run_id": "run_…",
  "from": "principal:…",
  "to": "principal:… | bot:<id> | role:revisar | room:<id>",
  "kind": "ask | inform | handoff | result | cancel",
  "body": "texto curto (≤ 4 KiB)",
  "refs": [
    {"type": "blob", "sha256": "…"},
    {"type": "board", "key": "plano"},
    {"type": "commit", "rev": "…"}
  ],
  "reply_to": null,
  "priority": 0,
  "deadline_ms": 0
}
```

**Semântica de entrega:**
- **Destino ocioso e quente:** `session/prompt` imediato (SLO-02).
- **Destino ocupado:** fila por destinatário (prioridade, depois chegada), entregue no `promptFinished`. Se o agente suportar injeção no turno, entrega na hora (o contrato `Chat.steerable` já existe; hoje `false`).
- **Destino frio:** o roteador pede ao pool; conta como handoff frio (SLO-04).
- **`role:` ou `room:`:** o roteador resolve o membro.
- **Garantias:**
  - pelo menos uma vez, com dedupe por `id`;
  - ordem preservada por par (origem, destino);
  - `agents.message_sent` é persistido antes do ack ao remetente e `agents.message_delivered` na entrega (commit WAL, sem fsync dedicado).
- **Esperas orientadas a evento:** `task_wait` acorda no primeiro evento relevante (timeout ≤ 60 s). Nada de polling (INV-10).

## 6. Handoff compacto

Em vez da transcrição inteira, o destino recebe:

```
[handoff de <origem> para <destino> · run "<título>" · tarefa <id>]
Resumo: <≤ 1.200 caracteres>
Próximo passo esperado: <uma frase>
Referências: diff base..HEAD (blob sha256:…), quadro: plano, riscos
Novidades desde sua última vez: <entradas da sala após read_seq>
```

- O delta usa `rm_members.read_seq` (tabela existente): o membro só recebe o que ainda não viu.
- Conteúdo grande vai **por referência** (`artifact_get`, `board_read`), sob demanda. Menos tokens de entrada significam TTFT menor.
- Limite de handoffs por run/sala: `maxHandoffs` (padrão 8 hoje em `RoomsViewModel`).

## 7. AgentRouter: rodízio [planejado: F1]

**Dimensões do rodízio:**
1. **Turno:** quem fala a seguir numa sala ou run.
2. **Fornecedor e conta:** quem atende a próxima tarefa.
3. **Papel:** quem implementa e quem revisa (diversidade).
4. **Failover:** quem assume quando um agente falha ou estoura a cota.

**Pipeline de escolha:**
1. **Candidatos** = agentes do papel (`[agentes]` do projeto ou membros da sala) ∩ permitidos pela política ∩ instalados e autenticados (`Setup.status`).
2. **Filtros:**
   - saúde: disjuntor abre após 3 falhas seguidas (`bt_bots.consecutive_failures`) e entra em meia-abertura após 60 s;
   - cota: janela do `Usage` acima de `limite_cota` → fora;
   - capacidade exigida (ex.: `loadSession` em tarefas longas);
   - diversidade: revisor ≠ fornecedor do implementador.
3. **Afinidade:** se a tarefa já tem sessão viva, mantém agente e conta. Só troca por falha.
4. **Pontuação** por estratégia, combinável com pesos:

| Estratégia | Critério |
|---|---|
| `rodizio` | Próximo da fila circular do papel |
| `menor_carga` | Menos sessões ocupadas |
| `mais_rapido` | Menor média móvel de TTFT e duração do turno (agente + modelo) |
| `cota` | Maior folga na janela de uso da conta |
| `custo` | Menor custo estimado (`te_task_usage`) |

5. **Desempate:** quente vence frio.
6. **Failover:** erro de cota, taxa ou processo → próximo candidato, com prompt de continuação (resumo + diff + plano). Registra `agents.failed_over`. A tela `FallbackPage.qml` do bot já existe para configurar a ordem.

**Configuração por projeto (`.zabot/project.toml`):**

```toml
[agentes]
orquestrador = ["claude-code"]
implementar  = ["claude-code", "codex", "opencode"]
revisar      = ["codex", "gemini"]      # nunca o mesmo fornecedor que implementou
testar       = ["opencode"]

[rodizio]
estrategia  = "cota+mais_rapido"        # a afinidade dentro da tarefa vale sempre
limite_cota = 0.85
failover    = true

[pool]
quentes_max  = 6
ociosidade_s = 600
```

## 8. Políticas de turno em salas

Usa as colunas existentes `rm_rooms.queue`, `turn_holder` e `handoffs`.

| Política | Quem fala a seguir | Uso |
|---|---|---|
| `dono` [existe] | Fila na ordem das @menções do dono | Conversa guiada |
| `rodizio` | Próximo membro da lista circular | Rodada de ideias ou revisão |
| `pipeline` | Ordem fixa por papel (planejar → implementar → testar → revisar) | Entrega |
| `livre` | Quem chamar `room_handoff` | Colaboração autônoma, limitada por `maxHandoffs` |

## 9. Gateway MCP (ADR-0009)

O agente recebe **um** servidor MCP: o `hub` (MCP-over-ACP, ou `zabot-hub-bridge` como fallback).
- **No núcleo:** os conectores do usuário (GitHub, Obsidian, MCP personalizados) ficam quentes no `zabotd`, com conexões persistentes e cache de `tools/list` (já existe em `ChatViewModel::m_mcpToolCache`). São expostos por `find_tools`/`call_tool`, com fixação de hash (`po_tool_definitions`).
- **Ferramentas promovidas:** as mais usadas por um bot aparecem direto no `tools/list` do hub, sem a ida a `find_tools`.
- **Ganho:** `session/new` mais rápido (sem N servidores stdio por sessão), menos processos, política e auditoria centralizadas.
- **Custo:** o agente não vê os conectores como ferramentas de primeira classe, o que custa uma chamada extra a `find_tools`; as ferramentas promovidas mitigam.

## 10. Medição

- `te_handoffs` (nova) registra cada handoff com `warm`, `requested_at_us`, `delivered_at_us`; `te_turn_metrics` (existe) registra TTFT e duração.
- Spans OpenTelemetry: run → tarefa → turno → chamada de ferramenta → handoff.
- A tela `Activity` mostra quem está quente e o tempo desde o último turno (papéis atuais `since`, `activity`, `waiting`).
- No CI, os testes de latência com `fake-acp-agent` falham se SLO-01, SLO-02 ou SLO-03 estourarem.

## 11. Trade-offs

| Escolha | Ganho | Custo |
|---|---|---|
| Pool quente | Handoffs em milissegundos | Memória (cada CLI Node ocupa dezenas a centenas de MB), daí os limites e a expulsão |
| Processo por perfil de sandbox | Isolamento por tarefa | Menos reaproveitamento de processos entre tarefas |
| Handoff compacto | Menos tokens, TTFT menor | O destino pode precisar buscar contexto sob demanda (`artifact_get`) |
| Afinidade sempre ligada | Cache de prompt do fornecedor quente, sem retrabalho | Rodízio só entre tarefas, nunca no meio de uma (exceto failover) |
| Gateway MCP | Sessões mais rápidas, política central | Uma chamada extra para descobrir ferramentas |
