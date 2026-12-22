---
id: ADR-0021
title: Social media module where agents draft and only the core publishes, after owner approval
status: accepted
date: 2026-12-21
related: [ADR-0004, ADR-0007, ADR-0009, ADR-0016, INV-01, INV-02, INV-05, INV-06, INV-08, INV-09, plan-social-media]
supersedes: null
---

# ADR-0021 — Social media module where agents draft and only the core publishes, after owner approval

## Context

The owner wants Zabot to run their social networks: plan, write, schedule, publish and measure. A public post is seen
within seconds and cannot be fully taken back, so publishing needs a stronger guarantee than reading a repository.

Facts verified in the code on 2026-12-21, before step SM-0. SM-0 fixed the first two the same day (see
[`docs/architecture/security.md`](../architecture/security.md), section 3.1); the others still hold.

- **The confirmation promised by connectors is not enforced by Zabot.** `ui/assets/connectors/x.json` marks `post_tweet` as
  `ask_always` and tells the owner that every publication asks for confirmation. No C++ code read the manifest's
  `tools[].mode`; only `ui/qml/features/store/ConnectorPage.qml` displayed it. `call_tool` went straight to the MCP server.
  The only confirmation left was the agent's own ACP request, which is cooperative (INV-08) and is not expected when the bot's approvals mode is `auto`.
- **Agents received connector credentials.** The chat put the result of `mcpServersFor()`, tokens included, in the
  `session/new` server list, which ADR-0009 item 4 forbids for the target design.
- **Secrets are in a plain 0600 file.** `ConnectorsViewModel` writes `connectors/secrets.json`,
  although the connector pages said the keys stay in the system keyring. `SecretVault` exists but the app does not use it.
- **Routines cannot publish on time.** They run in the UI process and open the session with an empty MCP list
  (`src/core/Features.cpp`, `RoutinesViewModel`). The next firing is kept only in memory (`m_next`), so a time that passes while the app
  is closed is lost.
- **Policy defaults allow it.** `PolicyEngine::evaluate` asks by default only for `git.push`, `pr.merge` and
  `secret.use:*` (`src/core/policy/PolicyEngine.cpp:323`).

The networks also differ a lot in what they allow. The facts and sources are in
[`docs/plan/social-media.md`](../plan/social-media.md).

## Decision

1. **Agents draft, the core publishes.** Native agents (INV-01) research, write and prepare media. No agent tool publishes,
   schedules or approves. Publishing is deterministic code in `zabotd`.
2. **Approval is bound to content.** The owner approves a SHA-256 over the canonical form of account, text, media hashes,
   options and scheduled time. Any change returns the post to `draft`. The approval is recorded in `po_approvals`.
3. **Policy action `social.publish:<network>`** joins the built-in defaults as `ask`. An `allow` rule may exempt an account
   only when the owner creates it explicitly.
4. **State machine per target:** `draft → approved → scheduled → publishing → published | failed | unconfirmed | missed`.
   A timeout or crash during `publishing` becomes `unconfirmed` and is never retried automatically: the core first looks
   for the post on the network, or asks the owner. This prevents duplicates.
5. **Durable schedule.** Due times live in SQLite. The scheduler arms one timer for the next due time and re-reads the
   table at startup. A post overdue by more than 60 minutes becomes `missed` and waits for the owner. When a network
   schedules natively (Facebook Pages, YouTube), Zabot uses that, so the computer may be off.
6. **Official APIs only.** No browser automation, private endpoints or shared passwords. A network whose rules do not
   accept a personal tool gets **assisted mode**: Zabot prepares the package and the owner posts it by hand.
7. **Credentials stay in `SecretVault`** and are read only by the publisher. The owner uses their own developer app on each
   network. Tokens never reach agents, logs or events (INV-09).
8. **New library `zabotsocial`** (`src/core/social/`) with one `SocialProvider` per network. It links `Qt6::Network`, which is
   part of qtbase; `zabotgoals`, `zabotorch` and `zabotcore` keep their current dependencies.
9. **Tables use the `so_` prefix**, in a new `social` migration module. Events follow `social.*` (INV-06).
10. **CLI first:** `zabotctl social`. A screen comes later as new QML files behind EXT-1; the 140 frozen files stay as
    they are (INV-02).
11. **The module is off by default.** Zabot remains a programming orchestrator for developers.

## Consequences

- **Benefits:** an agent that misbehaves, or that reads a malicious comment, cannot publish. Posts are not duplicated after
  a crash. The same gate protects every network.
- **Costs and what is lost:** one more module to maintain against APIs that change often. Fully automatic posting requires
  an explicit rule. TikTok is not automatic. Instagram and Threads images need temporary public storage.
- **Affected invariants:** none is changed. INV-08 and INV-09 gain a new case to test.

## Alternatives considered

| Alternative | Why not |
|---|---|
| Add one MCP connector per network and let agents publish | Publishing would depend on the agent asking first (INV-08), and agents would hold the tokens |
| Self-hosted Postiz behind a connector | Most large networks still need the owner's own developer apps. Its MCP tool accepts `draft`, `schedule` or `now`, and its docs do not describe a draft-only key. It adds a server to run. It remains a fallback if maintaining providers becomes too expensive |
| Browser automation with the owner's session | Breaks easily, risks the account and puts the logged-in session in the agent's reach |
| Use the existing routines as the scheduler | They live in the UI process and lose times that pass while the app is closed |

## Verification

- With an agent in "approve everything" mode, no sequence of tool calls produces a request to the fake network.
- Editing any approved field blocks publication until a new approval.
- `kill -9` during `publishing` leads to `unconfirmed` and exactly one post on the fake network.
- No token appears in the agent's environment, logs, events or `zabotctl` output.
- Acceptance criteria SM-0 to SM-4 in [`docs/plan/social-media.md`](../plan/social-media.md).
