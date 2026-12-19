---
id: ADR-0010
title: Continuous goal — autonomous loop driven by an instructions file
status: accepted
date: 2026-12-18
related: [arch-continuous-goals, ADR-0003, ADR-0004, ADR-0005, ADR-0008, INV-01, INV-07, INV-10]
supersedes: null
---

# ADR-0010 — Continuous goal: autonomous loop driven by an instructions file

> Item 3 (iteration and selection) and the backoff of item 5 are amended by
> [ADR-0012](0012-asynchronous-goal-lanes.md): lanes run asynchronously and propose to `best` one by one.

## Context
- The product owner asked for autonomous research as the **first agent model**. It generalizes to **any goal**:
  - the developer writes an **instructions file** and a verifiable goal;
  - the native agents work in a **loop**, for days if needed, until they **reach the exact goal** or until the **owner stops** them;
  - the loop follows the **graph**, the **parallelism** and the **role → model list** defined by the developer;
  - **a monitor agent** reviews progress from time to time.
- Typical case: searching for optimization algorithms. Each experiment is proposed, implemented and measured; only improvements are kept.
- The full orchestrator (task DAG, PR, CI) belongs to F1, and `zabotd` to F2 (ADR-0001). Waiting for them would delay the most requested mode.
- Pieces available today:
  - the ACP client (`src/core/AcpClient.*`), which depends only on QtCore;
  - git for worktrees;
  - the rotation and warm session guideline (ADR-0005).
- The full `zabot-sandbox` (ADR-0003) does not exist yet; `bwrap` is available on the target distributions.

## Decision
1. **"Continuous goal" mode** as the orchestrator's first flow model.
   - **Module:** `src/core/goals/`, QtCore only.
   - **Execution:** headless, through `zabotctl goal` (brought forward from F2 for this subcommand only).
   - **Future:** the same engine runs inside `zabotd` in F2, with the same spec and the same events.
2. **Developer input:**
   - `goal.json`, with the shape in [`goal-spec.schema.json`](../protocol/schemas/goal-spec.schema.json);
   - an **instructions file** in Markdown, **re-read on every iteration** (it can be adjusted while the loop is running).
3. **Iteration:**
   - **Lanes:** N parallel experiments. Each lane has its own git worktree and branch, starting from the best result.
   - **Graph:** each lane runs the DAG of `agent` nodes (role, `read`/`write` access) and `command` nodes. Write nodes never run in parallel with another node of the same lane.
   - **Protection:** protected paths (`.zabot/` by default, plus those the developer lists, such as the benchmark and the tests) are restored before measuring. This way no agent can alter the yardstick.
   - **Measurement:** commit, then the metric (command + regex, or a judge agent's score) and, optionally, the verification (a command that must exit with 0).
   - **Selection:** the best lane that beats the current best (honoring `min_delta`) advances `zabot/goal/<run>/best` via CAS (`update-ref` with an expected value). The others are discarded.
4. **Stopping:** the loop ends only on:
   - (a) goal reached (metric target hit, and verification passed, if any), when `stop_on_goal` is true;
   - (b) the owner's request (`zabotctl goal stop`, control file, `SIGINT`/`SIGTERM`, `systemctl --user stop`);
   - (c) limits the developer declares (`max_iterations`, `max_hours`; default: no limit).
   Errors **never** end the loop.
5. **Persistence regardless of capacity:**
   - **Agent failure:** retry with the role's next agent (failover).
   - **Quota exhausted:** cooldown (`quota_cooldown_s`) and rotation.
   - **Never-ending turn:** cancelled on timeout, new session.
   - **Full context:** session renewed every `session_max_turns` turns. The loop's memory lives outside the model (journal, best commit, notes).
   - **Iterations failing in a row:** increasing wait (`backoff_s`).
   - **All agents cooling down:** scheduled wait until the first one is back, with no polling.
6. **Roles → agents:**
   - Each role lists native agent profiles (agent, model, effort, ACP command).
   - **Assignment:** `rotate` (rotation by lane and iteration, default), `spread` (fixed agent per lane) or `failover` (order of preference).
   - **Warm sessions:** reused across iterations per `(lane, node, profile)`, with an LRU limit (ADR-0005).
7. **Two-layer supervision:**
   - **Deterministic supervisor** in code: timeout, failure, quota, wait.
   - Optional **monitor**: a native agent called every `every_minutes` and/or `every_iterations`. It receives the run summary and returns JSON with `notes`, `lane_hints` and `restart_sessions`. The notes go into the next prompts.
   - The monitor does **not** end the loop or change the goal.
8. **Run state** in `<data>/goals/<run_id>/` (data = `ZABOT_DATA_DIR` or `~/.local/share/zabot-orq`, ADR-0002):
   - `run.json`: snapshot for resuming;
   - `journal.jsonl`: `goals.*` events from [`events.yaml`](../ai/events.yaml);
   - `results.tsv`;
   - `logs/`;
   - `lanes/<k>/`: worktrees.
   Once the F0 store exists, the journal is imported into `ev_events`. Resuming: `zabotctl goal resume <run_id>`.
9. **Sandbox (INV-07) from day one, with bubblewrap** (first step of `zabot-sandbox`, ADR-0003; Landlock, seccomp and cgroups are left for F1):
   - **Default (`sandbox.mode: auto`):** with `bwrap` installed, every agent and every command (metric, verify, `command` nodes) runs isolated:
     - read-only root;
     - private `/tmp`, `/var/tmp` and `/run/user/<uid>`;
     - hidden home (tmpfs);
     - own PID, IPC and UTS namespaces;
     - host socket variables removed.
   - **Writes:** only in the lane's worktree and in the agent's own state directories (CLI credentials and sessions). The repository's `.git` is read-only.
   - **Network:** on for agents, which talk to the provider; off for commands.
   - **Engine git:** the worktree is written by agents, so the engine's git runs with:
     - `core.fsmonitor=false`, `core.hooksPath=/dev/null`, `--no-ext-diff`/`--no-textconv`;
     - a check of the worktree's `.git` file, restored if swapped.
   - **Without bwrap or with `mode: none`:** a temporary exception to INV-07 that only starts with `--accept-unsandboxed`.
   - **Extra layers:** ACP `fs/*` restricted to the worktree (`AcpClient::setFsRoots`). Permission requests are answered by the spec's policy (`allow`/`deny`), but they are not a security guarantee (INV-08): OpenCode, for example, does not ask for permission via ACP.
   - **Pinned model:** if the agent does not offer the requested model, the turn fails and failover kicks in. The engine does not silently carry on with the default model.
10. **INV-10:**
   - **No polling:** nothing on the agent-to-agent path polls. Stop control uses inotify (`QFileSystemWatcher`) and signals. Waits are timers scheduled for a known instant.
   - **Monitor timer:** the monitor's periodic timer is supervision, not message delivery.

## Consequences
- **Gains:**
  - the most requested mode runs now, without waiting for F1/F2;
  - the loop survives failures, quotas and full context, and only verified improvements reach the `best` branch;
  - the graph and the choice of models stay with the developer;
  - the spec is declarative, schema-validated and readable by agents.
- **Costs:**
  - the agent sandbox still shares the host network (abstract sockets and local services remain reachable) and does not limit CPU/memory. Mitigation: hidden home and `/run/user`, socket variables removed, commands without network; network isolation via proxy and cgroups in F1;
  - without bwrap, an agent can act outside the worktree through its own tools. Mitigation: explicit opt-in (`--accept-unsandboxed`);
  - warm processes consume memory (LRU limit);
  - parallel experiments multiply quota cost.
- **What is left for later:**
  - visualization in the UI (runs screen via EXT-1/EXT-2 in F1/F2);
  - control from the chat ("stop the loop") via the hub tool `goal_stop` in F1;
  - storage in SQLite (F0).
- **Invariants affected:** INV-07 is met with bwrap; the temporary, opt-in exception (item 9) applies only without bwrap. No others.

## Alternatives considered
| Alternative | Why not |
|---|---|
| Wait for the F1 orchestrator | Delays the most requested mode; the goal engine later becomes one of its flow models, with no rework |
| A single agent in an infinite session ("never stop" style in the prompt) | Dies with quota, context or a CLI crash; no parallelism, rotation or proof of improvement |
| Our own LLM loop calling APIs | Violates INV-01/ADR-0004 |
| Spec in TOML or YAML | Qt reads neither, and bots already use JSON. JSON Schema makes the spec validatable by agents and in CI |
| Let the agent measure and report the metric | Allows gaming the metric; measurement belongs to the engine, with protected paths |
| Monitor with power to stop or change the goal | The owner asked that only they can stop it; the monitor only guides and restarts sessions |

## Verification
- AC-F1-09 to AC-F1-14 in [`docs/plan/phases.md`](../plan/phases.md), covered by `tests/goals/` with the fake ACP agent (`tests/fakes/fake_acp_agent.py`) and a temporary `ZABOT_DATA_DIR`.
- `zabotctl goal validate` and the JSON Schema validate the examples in `docs/examples/`.
- `test_sandbox_blocks_escape_attempts` (a fake agent tries to write to home, to the checkout, to `.git`, and to swap the `.git` link for a repository with fsmonitor).
- Benchmarks with real agents in [`docs/benchmarks/`](../benchmarks/) (harness in `bench/goals/`).
