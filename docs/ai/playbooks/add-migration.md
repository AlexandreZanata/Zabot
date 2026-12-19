---
id: playbook-migration
title: Add a schema migration
status: current
updated: 2026-12-18
related: [arch-persistence, ADR-0007, INV-05, INV-11]
---

# Playbook: add a migration

**Use when:** a table, column or index changes.
**Prerequisite:** the `store` module exists [planned: F0]. Until then, do not change the schema.

## Steps

1. **Pick the module** (`agents`, `bots`, `events`, `execution`, `identity`, `memory`, `orchestration`, `policy`, `rooms`, `telemetry`, `workspaces`, `projects`, `scm`) and the next version. See `ev_migrations`.
2. **Create** `src/core/store/migrations/<module>/NNNN_<description>.sql`:
   - **expand:** only add (table, column with `DEFAULT`, index); no `DROP` or `RENAME` in the same version in which the new code starts using the field;
   - **contract:** removals only in a later version, after N-1 is no longer supported.
3. **Prefix and names:** the table uses the module prefix (`or_`, `ws_`, `po_`, `te_`…). Times in `*_at_ms`; JSON in `*_json`; booleans as `INTEGER CHECK (x IN (0,1))`.
4. **Projections:** if the table is a projection of events, register the events in `docs/ai/events.yaml` (`projects:`) and update the table in the same transaction as the event (INV-06).
5. **Tests:**
   - migrates from an empty database;
   - migrates from a fixture database of the previous version;
   - the N-1 binary opens the migrated database (INV-11);
   - the pre-migration backup is created.
6. **Docs:** update section 3 of `docs/architecture/persistence.md` and `docs/ai/modules.yaml` (`tables:`).

## Done when

- [ ] Idempotent migration, recorded in `ev_migrations`.
- [ ] N-1 test green.
- [ ] No database access outside `src/core/store/` (INV-05).
