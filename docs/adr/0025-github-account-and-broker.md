---
id: ADR-0025
title: GitHub account connected to Zabot, with the core as the only holder of the token
status: accepted
date: 2026-12-22
related: [ADR-0009, ADR-0016, ADR-0020, ADR-0021, ADR-0022, ADR-0023, INV-04, INV-08, INV-09]
supersedes: null
---

# ADR-0025 — GitHub account, MCP and CLI

## Context
- The owner wants to connect a GitHub account to Zabot, open projects from it, and use both the GitHub MCP server and `gh`.
- What exists: the `github` connector, with login through `gh` and the remote server `https://api.githubcopilot.com/mcp/`
  (`ui/assets/connectors/github.json`); `ConnectorGate`, which asks before every write; `ScmProvider`, an asynchronous `gh`
  wrapper for draft PR, checks, comments and merge. Missing: repository list, clone, push and choice of account.
- `gh` keeps several accounts, prints the token of one of them (`gh auth token --user`) and stores tokens in the system
  keyring when there is one.
- GitHub's device login needs no client secret. From 2027-01-05, newly registered apps only get tokens that expire.
- The MCP server can be limited by toolsets, by tool and to read-only.
- The official pages do not say whether the remote MCP server accepts the token of `gh`. Tested on 2026-12-22: it does, and
  offers 48 tools to it.

## Decision
1. **Connecting:** "Contas do GitHub" runs `gh auth login --web`; the owner signs in in the browser. Zabot stores only the
   account name. Several accounts are allowed and each project uses one.
2. **The core holds the token**, reads it from `gh` just in time and passes it by environment to `gh` and `git`, or by header
   to the MCP server. It does not change which account the owner's terminal uses: `gh auth login` makes the new
   account the active one, so Zabot puts the previous one back when the login ends.
3. **Three paths, one policy:**

   | Path | Who uses it | For |
   |---|---|---|
   | `git` and `gh` in the core (`ScmProvider`) | Zabot | List, clone, push, PR, checks, merge |
   | GitHub MCP through the hub | Agents | Issues, PRs, code search, Actions |
   | `gh` inside the session | Agents that use the terminal | A small `gh` on the session's PATH that sends the command to the core |

   Reads are free. Writes ask, unless the owner allowed that action for the project. Merge, deletion and repository creation
   always ask. A `gh` command that the core cannot classify asks.
4. **One project, one repository:** the gate compares the `owner` and `repo` of each call with the session's project. Another
   repository asks, even for reads of private ones.
5. **Fewer tools:** the MCP server receives only the toolsets in use (`context`, `repos`, `issues`, `pull_requests` and
   `actions` by default).
6. **Agents do not push.** They have no GitHub credential in the sandbox. The core pushes, opens the PR and records it.
7. **Later:** an own GitHub App with device login, with permissions per repository. It needs the owner to register the app.

## Consequences
- **Benefits:** one login for everything; no token in agents, logs or worktrees; the same rule for MCP and CLI.
- **Costs:** depends on `gh` being installed; its token covers every repository of the account, so the limit per project is
  Zabot's and not GitHub's, until item 7.
- **Affected invariants:** none; it applies INV-08 and INV-09.

## Alternatives considered
| Alternative | Why not |
|---|---|
| Hand the token to each agent | Any agent with a terminal could write to any repository |
| Only MCP | Does not clone or push large changes |
| Only `gh` | Agents without a terminal lose access, and MCP has better structured answers |
| Own GitHub App from the start | Needs registration and a login flow with renewal before anything works |

## Verification
- Step DM-2 in [`docs/plan/dev-mode.md`](../plan/dev-mode.md), with a fake `gh` and a fake MCP server.
- In a session, `env`, the process list and the files do not contain the token.

## Implementation notes (2026-12-22)
- "Sempre neste repositório" exists only for plain writes in the project's own repository. Merge, deletion, creation and
  anything unknown never offer it.
- The session's `gh` is a small script that calls the hub tool `gh_command`. While the owner has not answered, it ends with
  exit code 75, so that `gh … && next` stops there. The result arrives as a message.
- The core runs `gh` in an empty folder. What touches files or credentials of the computer is refused: `auth`, `config`,
  `extension`, `alias`, `secret`, `clone`, `checkout`, downloads, and options that read a file. Short options must be written
  apart (`-F body`, not `-Fbody` nor `-dF body`), because a glued one could hide another. `gh api` is a read only for `GET`.
- The agents get three tools instead of the 48 of the MCP server: `github_find`, `github_call` and `gh_command`.
