---
id: plan-social-media
title: Social media module plan
status: current
updated: 2026-12-21
related: [ADR-0021, ADR-0009, ADR-0016, arch-security, plan-phases]
---

# Social media module plan

What Zabot needs to plan, write, schedule, publish and measure posts on the owner's own social accounts. The design
decision is [ADR-0021](../adr/0021-social-media-publishing.md): agents draft, the owner approves, the core publishes.

Only step SM-0 is implemented. Paths and commands marked **[planned: SM-n]** do not exist yet.

## 1. How it works

```
content routine ──> native agents ──> draft ──> owner approves ──> schedule ──> publisher ──> network
 (weekly plan)      (text + media)   (so_posts)   (hash bound)      (zabotd)    (official API)    │
        ^                                                                                         │
        └───────────────────────────── metrics and comments, as read-only input <─────────────────┘
```

| Role | Who | What it delivers |
|---|---|---|
| Strategist | Native agent | Weekly calendar by goal and content pillar |
| Writer | Native agent | One idea adapted to each network's format |
| Reviewer | Native agent from another vendor | Facts, tone, brand rules, spelling |
| Approver | The owner | Final yes on the exact content |
| Publisher | `zabotd`, no AI | API call, retry rules, receipt |

## 2. What each network allows

Read from the official pages on 2026-12-21. "Own app" means the owner registers a developer app on that network.

| Network | Publishing to the owner's account | How to get the token | Main limits | Mode |
|---|---|---|---|---|
| LinkedIn, personal profile | Self-service: text, link, image, video (`w_member_social`) | Own app; the portal's token tool | Token lasts 60 days, refresh only for approved partners; 150 requests a day; reading own post metrics is restricted | Automatic |
| LinkedIn, company page | Requires approval; only registered legal organizations | Own app + access review | Page admin role | Later, if needed |
| Instagram | Professional account; Standard Access is enough for an own account | Own app; "Generate token" in the dashboard | Token lasts 60 days and can be refreshed; JPEG only; images must be at a public URL; no scheduling field found | Automatic |
| Threads | Until advanced access, only for accounts added as testers | Own app + tester role | 250 posts in 24 h; media must be at a public URL | Automatic |
| Facebook Page | `pages_manage_posts` | Own app | Native scheduling from 10 minutes to 30 days ahead | Automatic, native schedule |
| X | `tweet.write` | Own app, prepaid credits | US$ 0.015 per post, US$ 0.200 when the post has a link; no scheduling field in the endpoint | Automatic, paid |
| YouTube | `videos.insert` | Own app, OAuth on `127.0.0.1` | 100 uploads a day; native scheduling through `publishAt` on a private video | Automatic, native schedule |
| TikTok | Unaudited apps can only post privately, and the rules refuse tools made to post to one's own accounts | — | At most 5 pending drafts in 24 h | **Assisted** |

Points where the official pages disagree or are silent. Check them against the live account before relying on them:

- **Instagram daily limit:** 100 in one section, 50 in another and in the endpoint reference. The publisher reads
  `content_publishing_limit` instead of hard-coding a number.
- **Facebook Page:** the pages did not state plainly whether an own Page works without app review.
- **Google:** an app with external users in "Testing" status gets refresh tokens that expire in 7 days, so YouTube needs the
  app published.
- **LinkedIn:** the login flow asks for an HTTPS redirect. Loopback works only with PKCE, which LinkedIn enables on
  request. The portal's token tool avoids both.
- **X automation rules:** the page refused automated reading. The owner must read it before any reply feature is enabled.

Sources: [Instagram publishing](https://developers.facebook.com/documentation/instagram-platform/content-publishing),
[Instagram overview](https://developers.facebook.com/documentation/instagram-platform/overview),
[Instagram login](https://developers.facebook.com/documentation/instagram-platform/instagram-api-with-instagram-login/get-started),
[Threads](https://developers.facebook.com/documentation/threads/overview),
[Facebook Pages](https://developers.facebook.com/documentation/pages-api/posts),
[LinkedIn sharing](https://learn.microsoft.com/en-us/linkedin/consumer/integrations/self-serve/share-on-linkedin),
[LinkedIn access review](https://learn.microsoft.com/en-us/linkedin/marketing/community-management-app-review),
[LinkedIn token tool](https://learn.microsoft.com/en-us/linkedin/shared/authentication/developer-portal-tools),
[X pricing](https://docs.x.com/x-api/getting-started/pricing),
[YouTube audits](https://developers.google.com/youtube/data/guides/quota_and_compliance_audits),
[YouTube videos](https://developers.google.com/youtube/v3/docs/videos),
[Google OAuth](https://developers.google.com/identity/protocols/oauth2),
[TikTok guidelines](https://developers.tiktok.com/docs/en/content-sharing-guidelines).

## 3. What Zabot already has and what is missing

| Need | Today | Gap |
|---|---|---|
| Agents that write and review | Chat, rooms, orchestrator, rotation | A "Social media" agent and skills in `ui/assets/store/catalog.json` |
| Brand voice and rules | Instructions, notes and skills per agent | A brand file template in the content folder |
| Design | Canva connector | None for the first version |
| Weekly planning | Routines run an agent on a schedule | Enough to create drafts; not usable to publish (no connectors, times lost when the app is closed) |
| Confirmation before posting | Enforced for every connector call of the chat (`ConnectorGate`, SM-0) | Agents of the chat still run without a sandbox (SM-1) |
| Policy and audit | `PolicyEngine`, `po_approvals`, hash-chained `ev_events` | `social.publish:*` as a default `ask` |
| Token storage | `SecretVault` in `zabotcore` | `zabotctl secret set` takes the value as an argument, so it reaches the shell history: read it from standard input |
| Durable schedule | None in `zabotd` | Scheduler over `so_post_targets` |
| Network calls | `QNetworkAccessManager` only in the UI monolith | `zabotsocial` library with one provider per network |
| Media preparation | `ffmpeg` may be present on the machine | Convert to JPEG, check size, ratio and duration per network |
| Public image URL (Instagram, Threads) | None | The owner's S3-compatible bucket, short-lived signed links, deletion after publishing |

## 4. Data model [planned: SM-1]

| Table | Holds |
|---|---|
| `so_accounts` | Network, display name, vault key name, token expiry, enabled |
| `so_posts` | Idea, base text, language, origin (agent, run), AI-media flag |
| `so_post_targets` | One row per network: final text, options, `scheduled_at_ms`, state, `content_sha256`, approval, external id and URL |
| `so_media` | Blob hash, type, size, alt text, order |
| `so_attempts` | Each publishing attempt with its result, redacted |
| `so_metrics` | Dated snapshots per published target |

- **States:** `draft → approved → scheduled → publishing → published | failed | unconfirmed | missed`.
- **Events:** `social.post_drafted`, `social.post_approved`, `social.post_scheduled`, `social.post_published`,
  `social.post_failed`, `social.token_expiring`.
- The AI-media flag fills each network's disclosure field where one exists (X, TikTok, YouTube).

## 5. Interfaces [planned: SM-1]

- **Agents → Zabot:** the agent writes `posts/<slug>/post.json` and its media in the content folder, a git repository.
  `zabotctl social import` validates it and creates drafts. This works with every native agent, without a new hub tool.
- **Owner:** `zabotctl social import | list | show | approve | reject | schedule | cancel | accounts`. `approve` prints the
  final text, media and time for each network and asks for confirmation on the terminal.
- **Later (SM-3):** read-only hub tools (`social_calendar`, `social_metrics`) and `social_draft_save`. None of them publishes.

## 6. Steps

Each step is one PR or more, and is useful alone.

### SM-0 — Enforce connector confirmation (existing defect) — done 2026-12-21

- Apply the manifest's `tools[].mode` and the `read`/`write` access to every connector call, failing closed.
- Stop handing connector servers to `session/new`, read-only ones included: every call goes through `call_tool`. Agents
  without MCP-over-ACP get `find_tools`/`call_tool` from the hub over HTTP or the stdio bridge.
- Correct the connector notes that were untrue: tokens are in a 0600 file, not in the keyring, and the X API is paid per use.

**Accepted when:** with a fake MCP server and an agent in "approve everything" mode, an `ask_always` tool never runs without
the owner's answer, a `deny` tool never runs, and `read` access blocks write tools. The decision logic lives in a library
that builds with qtbase only, so CI covers it. Covered by `tests/connectors/`: `connector_gate_unit` (in CI) and
`connector_chat`, which drives the real chat view model and needs Qt Quick, so it runs only where that is installed.

**Not covered by SM-0:** the pending requests live in memory, so closing the app drops them without running them.

### SM-1 — Core without a real network

- `zabotsocial`, `so_` migration, state machine, scheduler, approval by hash, `zabotctl social`, fake provider.
- Policy default `social.publish:*` = `ask`; `zabotctl secret set` from standard input.
- Move connector secrets to `SecretVault` and run the chat's agents in the sandbox, without access to Zabot's data
  directory. Until then an agent with a shell can read `connectors/secrets.json` and skip the gate, so no social account
  should be connected through a connector.

**Accepted when:** the ADR-0021 verification list passes against a fake HTTP server, including `kill -9` during publishing.

### SM-2 — First networks

- LinkedIn personal profile first: the token comes from the portal and no public image storage is needed.
- Instagram next: image storage, JPEG conversion, container polling, token refresh, limit check.
- Warning 10 days before a token expires.

**Accepted when:** one real post per network, approved by the owner, is published at the scheduled minute and its URL is
recorded.

### SM-3 — Content team

- "Social media" agent, skills (`calendario-editorial`, `post-por-rede`, `revisar-marca`) and brand template in the store.
- Weekly planning routine, read-only hub tools, assisted mode for TikTok.
- Other networks the owner uses: Threads, Facebook Page, X, YouTube.

**Accepted when:** a weekly routine delivers a full calendar as drafts and publishes nothing.

### SM-4 — Results and conversation

- Metrics where the network allows them, and a weekly report that feeds the next plan.
- Comments as a read-only inbox; the agent drafts replies and the owner approves each one. Comments are untrusted text: they
  never change instructions, settings or approvals.
- Calendar and approval screen, as new QML files behind EXT-1, with an ADR and screenshots.

**Accepted when:** a comment that carries instructions for the agent changes nothing outside the draft reply.

## 7. What the owner needs to provide

1. The list of networks and accounts, and the order of priority.
2. A developer app on each network. Zabot cannot create accounts or accept terms for the owner.
3. For Instagram: a professional account, and an S3-compatible bucket for temporary images.
4. For X: prepaid credits and a spending limit.
5. The brand brief: audience, goals, topics, tone, forbidden subjects, posting frequency and examples of good posts.
6. ~~Approval of ADR-0021~~ (given on 2026-12-21).

## 8. Risks

| Risk | Mitigation |
|---|---|
| Wrong or embarrassing post goes public | Approval bound to the exact content; review by a second agent |
| Duplicate post after a timeout | `unconfirmed` state, no automatic retry |
| Computer off at the scheduled time | Native scheduling where it exists; otherwise `missed`, and the owner decides |
| Token expires and posts stop | Expiry stored and warned about 10 days ahead |
| Network changes its API or rules | One provider per network, contract tests, module off by default |
| Account restricted for automated behavior | Official APIs, no automatic replies, daily limits read from the network |
| Instructions hidden in comments | Read-only input, no publishing tool, approval of every reply |
