---
id: ADR-0003
title: Mandatory sandbox by default; deb and RPM as official channels
status: accepted
date: 2026-12-18
related: [arch-security, arch-linux, INV-07, INV-08]
supersedes: null
---

# ADR-0003 — Mandatory sandbox by default; official deb and RPM

## Context
- ACP permission is cooperative (INV-08). Today agents run without isolation and with `terminal: false` (`src/core/AcpClient.cpp:74`); their commands do not go through any policy.
- On Ubuntu 24.04+, unprivileged user namespaces require an AppArmor profile.

## Decision
1. Every task runs in **its own worktree + `zabot-sandbox` + a systemd scope** (INV-07):
   - F1: Landlock + `no_new_privs` + seccomp + cgroup;
   - F2: bwrap (mount/pid/ipc namespaces) + network proxy.
2. **Network:** `open` by default in the MVP; `restricted` (netns + allowlist proxy) and `offline` available and enforceable by managed policy.
3. **Official channels:** deb (APT) and RPM (dnf) with an AppArmor profile for `zabot-sandbox`. AppImage only for trying it out (sandbox reduced to Landlock). No Flatpak.
4. Turning off the sandbox requires an explicit policy rule, recorded in the audit log.

## Consequences
- **Benefits:** kernel-enforced guarantee against writes outside the worktree, reads of `~/.ssh` and of secrets, and exfiltration (in restricted mode).
- **Costs:**
  - some agents or tools need adjustments (their own nested sandboxes, tools that ignore the proxy);
  - there is no rootless installation with full isolation;
  - more packaging work (deb + RPM + AppArmor).

## Alternatives considered
| Alternative | Why not |
|---|---|
| Rely only on ACP permission | The agent can bypass it |
| Container (podman) per task as the default | Better isolation, but slow and integrates poorly with local toolchains; remains an option in F3 |
| Flatpak | Needs host tools and has to create its own sandbox; `flatpak-spawn --host` would defeat both |

## Verification
- AC-F1-04: agent tries `echo x >> ~/.bashrc` and reading `~/.ssh/id_*` → denied.
- AC-F2-05: with the restricted network, a host outside the allowlist → denied and audited.
