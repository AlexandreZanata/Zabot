---
id: ADR-0007
titulo: SQLite com escritor único, outbox e migrações por módulo
status: aceito
data: 2026-12-18
relacionados: [arq-persistencia, INV-05, INV-06, INV-11]
substitui: null
---

# ADR-0007 — SQLite com escritor único, outbox e migrações por módulo

## Contexto
- O banco é aberto a cada chamada na thread da UI (`src/core/Chat.cpp:519`) e o estado se divide entre o SQLite e vários JSON.
- O esquema original já é modular (`ev_migrations`), com event store (`ev_events`) e projeções que guardam `last_seq`.
- As tabelas `me_*_fts` usam FTS5.

## Decisão
1. **Escritor único:** `StoreWriter` em thread própria, com commits agrupados (≤ 5 ms). Leitores com uma conexão por thread. A UI nunca abre o banco.
2. **PRAGMAs:** WAL, `synchronous=NORMAL`, `foreign_keys=ON`, `busy_timeout=5000`. Em home NFS: `locking_mode=EXCLUSIVE` ou banco em disco local.
3. **Eventos:** evento + projeção + outbox na mesma transação; push após o commit; clientes retomam por `seq`. Sem event sourcing completo.
4. **Migrações** por módulo em SQL embutido, em estilo expandir/contrair, com backup antes.
5. **SQLite próprio** (amalgamation com FTS5) pela API C, no lugar do QtSql.
6. Os JSON com tabela equivalente migram na F0/F1; definições de bot e rotina continuam arquivos.

## Consequências
- **Ganhos:** fim dos travamentos por IO; retomada e auditoria pelo mesmo log; caminho de escrita rápido o bastante para SLO-02.
- **Custos:** mais código de infraestrutura; o QtSql deixa de ser usado; disciplina de migração.

## Alternativas consideradas
| Alternativa | Por que não |
|---|---|
| Event sourcing completo com replay | Custo alto para o ganho |
| Um banco por módulo | Perde transações entre módulos (evento + projeções) |
| Manter QtSql | Sem controle de FTS5, backup e erros estendidos |

## Verificação
- AC-F0-03: grep sem `QSqlDatabase`/`sqlite3_open` fora de `src/core/store/`.
- AC-F0-04: teste N-1 lê o banco migrado.
