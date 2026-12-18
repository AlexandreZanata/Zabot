---
id: playbook-migracao
titulo: Adicionar uma migração de esquema
status: vigente
atualizado: 2026-12-18
relacionados: [arq-persistencia, ADR-0007, INV-05, INV-11]
---

# Playbook: adicionar uma migração

**Use quando:** uma tabela, coluna ou índice muda.
**Pré-requisito:** o módulo `store` existe [planejado: F0]. Antes disso, não altere o esquema.

## Passos

1. **Escolha o módulo** (`agents`, `bots`, `events`, `execution`, `identity`, `memory`, `orchestration`, `policy`, `rooms`, `telemetry`, `workspaces`, `projects`, `scm`) e a próxima versão. Veja `ev_migrations`.
2. **Crie** `src/core/store/migrations/<modulo>/NNNN_<descricao>.sql`:
   - **expandir:** só adicione (tabela, coluna com `DEFAULT`, índice); nada de `DROP` ou `RENAME` na mesma versão em que o código novo passa a usar o campo;
   - **contrair:** remoções só numa versão posterior, depois que a N-1 deixar de ser suportada.
3. **Prefixo e nomes:** a tabela usa o prefixo do módulo (`or_`, `ws_`, `po_`, `te_`…). Tempos em `*_at_ms`; JSON em `*_json`; booleanos como `INTEGER CHECK (x IN (0,1))`.
4. **Projeções:** se a tabela é projeção de eventos, registre os eventos em `docs/ai/eventos.yaml` (`projeta:`) e atualize-a na mesma transação do evento (INV-06).
5. **Testes:**
   - migra de um banco vazio;
   - migra de um banco de fixture da versão anterior;
   - o binário N-1 abre o banco migrado (INV-11);
   - o backup pré-migração é criado.
6. **Docs:** atualize a seção 3 de `docs/arquitetura/persistencia.md` e `docs/ai/modulos.yaml` (`tabelas:`).

## Pronto quando

- [ ] Migração idempotente, registrada em `ev_migrations`.
- [ ] Teste N-1 verde.
- [ ] Nenhum acesso ao banco fora de `src/core/store/` (INV-05).
