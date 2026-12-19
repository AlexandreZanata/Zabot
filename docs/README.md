# Zabot documentation

**AI-first** documentation: written so that AI agents (and people) find the right answer by reading little. Every page has
frontmatter (`id`, `status`, `updated`, `related`), stable IDs (`INV-nn`, `ADR-nnnn`, `SLO-nn`…) and exact paths.
The catalogs in `docs/ai/` are machine-readable and are part of the contract (INV-14).

## How the pages are organized

| Folder | Contents | When to read |
|---|---|---|
| [`ai/`](ai/) | Manifest, modules, events, glossary and playbooks | Always start with [`manifest.yaml`](ai/manifest.yaml) |
| [`architecture/`](architecture/) | Target architecture by topic | Before designing or changing a module |
| [`protocol/`](protocol/) | core-rpc and hub tools protocols, continuous goal spec, with JSON Schema | When touching IPC, MCP tools or `goal.json` |
| [`examples/`](examples/) | Example specs, validated by the `goals_e2e` test | When writing a continuous goal |
| [`benchmarks/`](benchmarks/README.md) | Filtered results of continuous-goal runs with real agents | Before tuning the engine, a scenario or an instructions file |
| [`adr/`](adr/) | Architecture decisions | Before contradicting any decision |
| [`plan/`](plan/) | Phases, acceptance criteria, risks and alternatives | When planning work |
| [`baseline/`](baseline/) | How the code is today | When refactoring what already exists |
| [`status.md`](status.md) | What has been implemented and verified in the codebase | To know what already works |

## Maintenance rules

1. **Source of truth:** for the current state, the code rules; for the target, the ADRs and `docs/architecture/`. Divergence = documentation bug.
2. **Same PR:** changed behavior, a contract, table, event or tool → update the page and the catalog in the same PR.
3. **Status:** `current` (applies now), `proposed` (awaiting decision), `superseded` (kept for history, with a link to the replacement).
4. **Conciseness:** tables and lists instead of long prose; each fact in one place only, with links to it.
