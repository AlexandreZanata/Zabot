---
id: ADR-0002
title: Own technical identity and read-only import from 0.6.x
status: accepted
date: 2026-12-18
related: [arch-persistence, arch-linux, INV-12]
supersedes: null
---

# ADR-0002 — Own technical identity and read-only import from 0.6.x

## Context
- The zabot 0.6.x app may be installed on the same machine, with:
  - the `zabot` package in `/opt/zabot` and `zabot.desktop`;
  - an APT repository with unattended-upgrades on the `zabot` origin;
  - data in `~/.local/share/zabot`.
- The current codebase reads and writes that same directory and the same `zabot.db`, with ad hoc safeguards (`connectors/clone-state.json`, `local-chat.json`, a guard against starting the sidecar alongside the original app).
- Two apps migrating and writing the same database is a recipe for logical corruption. A package of ours named `zabot` would collide in APT.
- `src/core/Bots.cpp` looks for Node in `/opt/zabot/node/bin/node`.

## Decision
1. The new product has its **own technical identity**, defined in a single place: `docs/ai/manifest.yaml` → `identity`. Value **confirmed** on 2026-12-18: `zabot-orq`, app id `io.github.alexandrezanata.Zabot`.
2. Its own data directory (`~/.local/share/zabot-orq`) keeps the **same per-module format** as `zabot.db` (`ev_migrations`).
3. `zabotctl import-legacy` imports from 0.6.x **read-only** (`mode=ro`), idempotently. Nothing is written to the legacy directory (INV-12).
4. F0 changes the `dataDir()` default (`src/core/Util.h`) and the Node path to the manifest value. `ZABOT_DATA_DIR` still applies.

## Consequences
- **Benefits:** no risk to 0.6.x; the schema is free to evolve (INV-11); packages without collisions.
- **Costs and what is lost:** the two apps no longer see the same conversations live; whoever migrates runs the importer.
- **Identifier:** `zabot-orq` confirmed on 2026-12-18. Changing it later requires a new ADR that supersedes this one, with a data and package migration plan.

## Alternatives considered
| Alternative | Why not |
|---|---|
| Share `~/.local/share/zabot` | Concurrent writes, cross migrations, sidecar collisions |
| In-place successor (same `zabot` package) | Would only make sense if we controlled the 0.6.x APT repository and retired 0.6.x on the machine |

## Verification
- AC-F0-05: importer tested with the legacy directory mounted read-only.
- CI grep: no hardcoded `/opt/zabot/` or `.local/share/zabot` path in `src/` outside the importer (`src/core/store/legacy/`).

## Implementation notes (2026-12-22)
- The app writes to `~/.local/share/zabot-orq/app` and the core to `~/.local/share/zabot-orq`. Before, the rebuilt app wrote to
  `~/.local/share/zabot` by default, against INV-12.
- `packaging/user/install.sh` installs for one user, without root, in `~/.local/opt/zabot-orq`. With `--import`, the first
  installation copies agents, chats and appearance. Logins, connected apps, channels and routines are not copied: the same
  WhatsApp session or the same login in two copies would break both, and a routine would run twice.
