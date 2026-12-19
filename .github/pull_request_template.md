## What changes

<!-- One or two sentences. Phase (F0–F3) and module from docs/ai/modules.yaml. -->

## Why

<!-- Acceptance criterion (AC-Fx-nn), ADR or bug that motivates the change. -->

## Checklist (AGENTS.md §7)

- [ ] No diff in `ui/qml/`, or EXT-1/EXT-2 with an ADR and before/after screenshots (INV-02)
- [ ] Context object surface preserved (INV-03)
- [ ] No blocking on the UI thread (INV-04)
- [ ] Database only via `src/core/store/`; event and projection in the same transaction (INV-05, INV-06)
- [ ] Agent work only via native ACP agents (INV-01); agent-to-agent path without polling (INV-10)
- [ ] Tests with a temporary `ZABOT_DATA_DIR`; no secrets or personal data (INV-15)
- [ ] Docs and catalogs (`docs/ai/*.yaml`, `docs/protocol/schemas/*.json`) updated in the same PR (INV-14)

## How it was verified

<!-- Commands run and their results. -->
