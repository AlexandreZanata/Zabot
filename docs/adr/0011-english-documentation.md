---
id: ADR-0011
title: English documentation; product UI stays PT-BR
status: accepted
date: 2026-12-18
related: [INV-13, INV-14, arch-principles]
supersedes: null
---

# ADR-0011 — English documentation; product UI stays PT-BR

## Context

INV-13 said "UI and docs in PT-BR; code identifiers, methods, events and tables in English". The documentation was
written AI-first in PT-BR, which mixed two languages in every page (PT-BR prose around English identifiers, event
names, paths and schema keys). The product owner decided on 2026-12-18 to standardize all project documentation in
English, always. The product UI (the 140 frozen QML/JS files, INV-02) and the messages the product prints for its
users stay in PT-BR.

## Decision

1. **English:** all documentation (`AGENTS.md`, `CLAUDE.md`, `GEMINI.md`, `README.md`, `llms.txt`, everything under
   `docs/`, `bench/**/README.md`, benchmark reports), ADRs, playbooks, machine-readable catalogs (keys and prose of
   `docs/ai/*.yaml`), JSON Schema descriptions, code comments, commit messages and PR descriptions, together with
   code identifiers, events and tables (already English).
2. **PT-BR:** the product UI and user-facing messages: QML strings, `zabotctl` output, engine log lines and
   status/stop reasons shown to the user. Docs that quote such a message keep it verbatim, in quotes, with an English
   gloss when needed.
3. **Paths and IDs:** documentation paths and frontmatter ids move to English names (`docs/architecture/`,
   `docs/plan/`, `docs/protocol/`, `docs/examples/`, `arch-*`, `plan-*`…). Stable IDs (INV, P, ADR, AC, R, SLO, EXT,
   F0–F3) keep their numbers.
4. **Existing code comments** in PT-BR are translated when the surrounding code changes; new code is commented in
   English from now on.
5. Conversation with the product owner keeps happening in their language; this ADR is about artifacts in the
   repository.

## Alternatives considered

- **Keep PT-BR docs (status quo):** rejected by the product owner; it also kept docs bilingual in practice.
- **Bilingual docs (PT-BR + English):** doubles the maintenance cost and breaks INV-14 (docs change in the same PR)
  in practice, because one language always lags.
- **Move the UI to English too:** out of scope; the UI is frozen (INV-02) and its audience is PT-BR. It can be
  revisited by a new ADR with i18n support.

## Consequences

- INV-13 is reworded (see `principles-and-invariants.md` and `docs/ai/manifest.yaml`).
- Every doc path and catalog key was renamed in one change; links were rewritten and checked.
- Contributors and agents must write docs, comments and commits in English; reviewers reject new PT-BR prose in docs.
- The glossary now maps English terms to the PT-BR UI terms, so UI work can still find the right labels.

## Verification

- Review checklist item in the PR template (docs in English).
- F0: a docs-language lint in CI (flags PT-BR prose outside quoted UI strings in `docs/`, root docs and catalogs).
- The docs link checker validates every relative link after the path renames.
