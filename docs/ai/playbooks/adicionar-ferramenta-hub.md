---
id: playbook-ferramenta-hub
titulo: Adicionar uma ferramenta do hub
status: vigente
atualizado: 2026-12-18
relacionados: [hub-tools, ADR-0009, INV-10, INV-14]
---

# Playbook: adicionar uma ferramenta do hub

**Use quando:** um agente nativo precisa de uma capacidade nova do Zabot (ex.: `task_*`, `board_*`).
**Não use para:** integrar um app externo. Isso é um conector, exposto pelo gateway via `find_tools`/`call_tool`.

## Passos

1. **Contrato primeiro.**
   - Em `docs/protocolo/schemas/hub-tools.schema.json`: adicione o `inputSchema` em `$defs`, a entrada em `x-tools` (nome, descrição curta em PT-BR dirigida ao agente, escopos, fase) e os campos de saída em `x-outputs`.
   - Em `docs/protocolo/hub-tools.md`: adicione a linha na tabela.
2. **Escopo.** Defina os papéis que veem a ferramenta (seção 2 de `hub-tools.md`). Ferramenta que muda estado fora do worktree precisa de ação de política (`docs/arquitetura/seguranca.md`).
3. **Handler.**
   - **[planejado: F0+]** `src/core/hub/tools/<nome>.cpp`, registrado no `ToolRegistry`.
   - **[existe]** Enquanto o hub não foi extraído: `ChatViewModel::handleHubTool` em `src/core/Chat.cpp` e `hubToolSchemas()`.
4. **Regras do handler:**
   - assíncrono; nada de IO síncrono nem espera em laço (INV-04, INV-10);
   - escrita via `StoreWriter`; responda após o commit (SLO-01);
   - eventos novos entram em `docs/ai/eventos.yaml`;
   - erros com `isError: true` e uma mensagem que diga ao agente o que fazer.
5. **Testes:**
   - unitário do handler;
   - roteiro no `fake-acp-agent` chamando a ferramenta;
   - teste de escopo (papel sem permissão não vê a ferramenta no `tools/list`);
   - medição de latência (SLO-01).
6. **Docs no mesmo PR** (INV-14).

## Pronto quando

- [ ] Schema válido (`python3 -c "import json,jsonschema; …"` no CI).
- [ ] Handler sem bloqueio, com teste de escopo e de latência.
- [ ] `hub-tools.md`, `eventos.yaml` e, se aplicável, `modulos.yaml` atualizados.
