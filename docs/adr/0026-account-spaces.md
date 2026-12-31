---
id: ADR-0026
title: Account spaces that let two logins of the same agent work side by side
status: accepted
date: 2026-12-22
related: [ADR-0003, ADR-0004, ADR-0022, INV-09, INV-12]
supersedes: null
---

# ADR-0026 — Account spaces

## Context
- The owner wants two accounts of Claude Code, of Antigravity or of another agent signed in on the same computer.
- Today each account is a folder in `<data>/accounts/<agent>/<id>`, passed to the agent by a variable for four agents only:
  `CLAUDE_CONFIG_DIR`, `CODEX_HOME`, `GEMINI_CLI_HOME` and `QWEN_HOME` (`src/core/Bots.cpp:1223`).
- Two defects were found by reading that function:
  1. choosing "Conta do sistema" points the agent to a folder named `system`, which is not the system login;
  2. with the system account as default and one added account, the added one is used, against what the screen shows.
- **Antigravity**, tested on 2026-12-22 with `agy login --status` (only the exit code was read):

  | Environment | Signed in? |
  |---|---|
  | Normal | Yes |
  | Another `HOME` | No |
  | `ANTIGRAVITY_APP_DATA_DIR` or `GEMINI_HOME` changed | Yes, so they do not separate accounts |
  | Normal `HOME`, without access to the system keyring | No |

  The login depends on the home folder **and** on the keyring. A second login in another `HOME` could overwrite the first one
  in the keyring; this was not tested, because it needs a real login.
- The built-in catalog starts Antigravity with the command `antigravity` (`src/core/Bots.cpp:106`), which on this machine is
  the editor; a launch definition stored in the database may replace it. The agent that speaks ACP is `agy acp`.

## Decision
1. **Space** = a named group of logins ("Pessoal", "Trabalho"), with a color. Each space holds at most one login per agent and
   one GitHub account. The computer's normal logins appear as the space "Este computador".
2. **Each agent declares how it separates accounts:**

   | Kind | How | Agents |
   |---|---|---|
   | `env` | Variable that points to the account's folder | Claude Code, Codex, Gemini CLI, Qwen |
   | `home` | Private home folder and private keyring inside the sandbox; the project folder stays visible | Antigravity, and others after a test |
   | `single` | Not separable: the screen says that only one account is possible | Whatever fails the test |

3. **A kind is only declared after a test with two real logins**, in which signing in to B leaves A signed in, and signing out
   of B does not touch A. The owner does the logins; Zabot never sees the password.
4. **The account is always explicit.** "Este computador" means no variable at all. Zabot never picks an account because it is
   the only one in the folder. The session shows which space each role is using.
5. **Roles may mix spaces:** the commander in "Pessoal" and the heavy work in "Trabalho", in the same session.
6. **Existing accounts** become spaces without moving files or signing in again.

## Consequences
- **Benefits:** two accounts of the same agent at the same time; the choice shown is the one used.
- **Costs:** the `home` kind needs the sandbox and a keyring per space; each agent needs its own test.
- **Affected invariants:** none. INV-12: existing accounts are read where they are; new ones go to the new data directory.
- Using several accounts is subject to each provider's terms. Zabot does not alternate accounts by itself to get around a
  limit; ADR-0022 item 5 leaves that off.

## Alternatives considered
| Alternative | Why not |
|---|---|
| One Linux user per account | Needs administrator rights and separates the project files too |
| Containers per account | Heavy, and duplicates gigabytes, which ADR-0023 fights |
| Swap credential files before each run | Two sessions at the same time would mix accounts |

## Verification
- Step DM-4 in [`docs/plan/dev-mode.md`](../plan/dev-mode.md).
- A unit test covers the four cases of item 4, including the two defects above.

## Implementation notes (2026-12-22)
- Claude Code, Codex, Gemini CLI and Qwen use `env`; Antigravity uses `home`; the others are `single`.
- `home` starts the agent with its own home folder, its own D-Bus (`dbus-run-session`) and its own `gnome-keyring`, inside the
  sandbox. The key of that keyring is random and stays in the computer's vault. The system needs the packages `dbus` and
  `gnome-keyring`; without them the screen says so.
- A space always stands for an account of its own. Antigravity in "Este computador" uses the normal login, and a second one
  needs a space.
- Item 6: the page offers the logins that 0.6.x or the providers screen already have in a folder ("Usar em um espaço"). The
  space points to that folder; nothing is copied, because two copies of a login that renews itself would break each other.
  The agent itself goes on writing its login there; Zabot does not.
- **Item 3 is still open:** the kinds were tested with fake agents and with the real `agy` without a login. The test with two
  real logins needs the owner; until then, whether signing out of one account leaves the other signed in is not proven for any agent.
