---
id: arch-continuous-goals
title: Continuous goal — autonomous research and goal loop
status: current
updated: 2027-01-01
related: [ADR-0010, ADR-0012, ADR-0013, ADR-0005, ADR-0008, arch-native-agents, arch-orchestrator]
schema: docs/protocol/schemas/goal-spec.schema.json
---

# Continuous goal

**What it is.** Zabot's first agent model. The developer writes:
- an **instructions file** (the researcher's "program");
- a **verifiable goal**.

The **native agents** work in a **loop**, for hours or days, until they **reach the exact goal** or until the **owner stops** them. This covers autonomous research (e.g. searching for an optimization algorithm) and any goal that can be measured by a command or by a judge agent.

**Who decides what.** The developer defines:
- the node graph;
- the parallelism;
- which model plays which role.

Zabot takes care of the rest:
- worktrees;
- honest measurement;
- rotation;
- failure recovery;
- persistence.

Decision and limits in [ADR-0010](../adr/0010-continuous-goals.md); asynchronous lanes in [ADR-0012](../adr/0012-asynchronous-goal-lanes.md); paired measurement in [ADR-0013](../adr/0013-paired-goal-measurement.md). State: **[exists]** as `zabotctl goal` (headless). The UI screen comes in F1/F2.

## 1. How the lanes work

Each lane is an **independent loop of attempts** (ADR-0012). No lane waits for another one: as soon as a lane's
candidate is measured, it is proposed to `best` and the lane starts its next attempt.

```mermaid
flowchart TD
    A[lane k: next attempt] --> B{agents available<br/>for every role?}
    B -- no --> W[lane waits until<br/>the first one is back] --> A
    B -- yes --> R[reset the lane to the current best]
    R --> G[spec graph:<br/>agents and commands]
    G --> P[revert protected paths<br/>→ commit → metric → verify]
    P --> Q[proposal queue:<br/>one lane at a time]
    Q --> M{best moved since<br/>the attempt started?}
    M -- no --> C{beats best<br/>by min_delta?}
    M -- yes --> RB[replay the change onto the new best<br/>three-way merge → measure again]
    RB --> C
    C -- yes --> K[update-ref best via CAS<br/>KEPT]
    C -- no --> D[discarded]
    K --> T{goal reached?}
    T -- yes --> F[end: goal_met<br/>other lanes cancelled]
    T -- no --> N[pause / backoff of this lane] --> A
    D --> N
```

- **Lanes (`graph.lanes`)** are parallel experiments that run at their own pace.
  - Each one has its own worktree and branch (`zabot/goal/<run>/lane-<k>`).
  - Every attempt starts from the best result at that moment (`zabot/goal/<run>/best`).
  - **Iteration** is counted per lane: lane k's iteration n is its n-th attempt. The pair (iteration, lane) names the
    attempt's logs (`logs/iter-<n>/lane-<k>-*`), commit and events, and drives `rotate`.
  - The developer's main checkout is never touched.
- **Graph:** each lane runs the DAG of `graph.nodes`/`graph.edges`. Independent nodes run in parallel.
  - **`agent` node:** one turn of a native agent in the given role. `access: "read"` only reads; `"write"` modifies files.
  - **`command` node:** a shell command (tests, lint, build). Its output feeds the following nodes. `on_fail: "discard"` discards the lane.
  - **Chaining:** each node's output goes into its successors' prompts.
  - **`continue`:** reuses the **same session** of an ancestor node (same agent, same context). Typical in "explore → implement → fix".
  - **Safety rule:** a writing node never runs alongside another node of the same lane. `zabotctl goal validate` rejects a graph that would allow it.
- **Baseline:** before the first iteration the engine measures the starting commit. If the metric cannot be measured
  there (missing command, broken environment), the run ends at once with `setup_failed` instead of spending agent
  turns that could never be evaluated; set `goal.metric.baseline: "optional"` when the baseline is unmeasurable on
  purpose.
- **Measurement** (always by Zabot, never by the agent):
  1. Protected paths are restored: tracked files the agent changed there go back to the base.
  2. The engine makes the commit.
  3. The metric runs (`goal.metric.command` + `pattern`, or the judge agent's score `goal.metric.judge`), once or
     `goal.metric.samples` times with an aggregate (median by default), so a lucky sample does not become the best.
     Every run of a command metric gets a seed on its standard input (see **Metric environment** below).
  4. If the candidate improves, `goal.verify` runs.

     **Repair turn** (`goal.verify.repair_turns` > 0, ADR-0014): when the verification fails on a candidate built on
     the current best, the agent of the last writing agent node gets one turn to fix it, up to `repair_turns` times
     per attempt, in its own session. It repairs even while cooling down, if the cooldown comes from that node's own
     timeout and the node's partial work was salvaged. Cooling down for any other reason, another agent of the role
     repairs it, in a fresh session.
     - **Before the turn:** the lane goes back to exactly the candidate's commit.
     - **The prompt:** the metric against its reference, and the last 4,000 characters of the verification's
       output.
     - **After the turn:** the candidate and its repair become one commit on the attempt's base, measured and
       verified again from scratch. A repair that leaves the tree unchanged outside the protected paths ends the
       attempt as `verify_failed` without a new measurement.
     - **Events:** `goals.repair_requested`; the turn's `goals.turn_finished` carries `repair`; a kept candidate's
       `goals.candidate_kept` carries `repairs`.
  5. **Goal confirmation** (`goal.metric.confirm_samples` > 0): a candidate whose value meets the target is measured
     again with that many fresh runs (same aggregate) before it is proposed, while the proposal stays with its lane so
     `best` cannot move. The fresh value replaces the first one: a value picked because it met the target is biased in
     the candidate's favour (on random inputs, a median of 3 still moved by ±0.5 around a 9.5 target in the
     2026-12-19 benchmarks). If the fresh value still meets the target, the goal is met; if it only improves on `best`,
     the candidate is kept with the fresh value and the loop goes on; otherwise it is discarded as `unconfirmed`. Every
     confirmation emits `goals.goal_confirmation`. A baseline that already meets the target is not confirmed.
     Size `confirm_samples` to the noise of the metric: with real agents on `compression-random@hard`, 3 fresh runs
     rejected two lucky 9.84s, but one of the two goals they confirmed measured 9.20 over 9 more runs; 9 runs
     separate the two. Size it from the metric's spread over many inputs, pooled from more than one draw: one draw of
     30 seeds suggested that luck meets the `compression-random@hard` target in under 1% of 9-run confirmations,
     while 69 pooled seeds put it at 5.9% (21 runs: about 1%; round 5).
  6. **Paired measurement** (`goal.metric.paired: true`, ADR-0013): for metrics whose inputs are random (generated
     corpora, sampled instances) or whose host drifts (timings), a candidate is only compared with a reference measured
     **on the candidate's own seeds**:
     - right after step 3, the lane's worktree is reset to the commit the candidate was built on, the metric runs again
       with the same seeds in the same order, and the worktree goes back to the candidate. "Improves" (for
       `goal.verify` in step 4, and for the replay onto a newer best) means beating that reference by `min_delta`;
     - when `best` moved meanwhile, the current best is measured on the candidate's seeds at the proposal, while the
       proposal is held (as for a goal confirmation), so `best` cannot move between the reference and the CAS;
     - the stored value of `best` is still the kept candidate's own value; values from different measurements are not
       compared with each other any more, and the agents' prompt says so;
     - with `confirm_samples`, the confirmation still measures the candidate alone on fresh seeds and decides only the
       target: the improvement was already decided on common seeds, so the candidate is kept with the fresh value.

     Cost: each candidate (and each combination) is measured twice, `samples` runs each. Worth it when the inputs
     vary: on `compression-random`'s generator, two compressors that differ by about 0.01 differed by up to ±0.39
     (median of 3) on separate inputs, and by at most 0.01 on shared ones.

     Set `min_delta` for the paired noise, not the unpaired one. In round 4 (2026-12-19), `min_delta` 0.1 had been
     chosen for unpaired medians that moved ±0.5. It discarded 12 candidates, and every one was a real gain of
     0.02–0.09 on 9 of 9 fresh seeds. `compression-random` now uses 0.02
     ([round-4 report](../benchmarks/2026-12-19-round-4/REPORT.md)).

  **Before every metric command and verification run** (each sample, the baseline, a confirmation, the re-measurement
  of a combination, a paired reference), protected paths are made to hold exactly what the measured commit holds:
  untracked and git-ignored files under them are removed (`git clean -ffdx -- <protected>`) and tracked files changed
  since the commit are restored (`goals.protected_reverted` with `stage: "measurement"`). Ignored files survive the
  `git clean -fd` between attempts and never show in a diff. A review on 2026-12-19 found that an agent could plant
  `bench/__pycache__/costclock.cpython-312.pyc`, compiled with an unchecked hash (PEP 552). Python loads such a file
  without reading the protected source, so the planted file decided the metric's output. The same worked for
  `tests/__pycache__/` against `goal.verify`. The metric also runs the candidate's code, which could rewrite a
  protected file for the next sample or for the verification. The reset at the start of each attempt also removes
  untracked and ignored files under protected paths, whatever `workspace.clean` says. Outside protected paths ignored
  files stay (build caches): a metric that could load one of them must guard against it itself (section 6).
- **Metric environment:** the metric command, `goal.verify` and `command` nodes get `ZABOT_GOAL_RUN_ID`,
  `ZABOT_GOAL_LANE` and `ZABOT_GOAL_ITERATION`.
  - **The seed.** Each run of a command metric also gets a seed on its **standard input**, a pipe: a 64-bit decimal
    integer and a newline, then end of input (other commands get `/dev/null`). It is drawn from the system CSPRNG when the
    measurement starts (after the candidate is committed), one per sample; a paired reference reuses the candidate's
    seeds.
  - **Never in the environment or the arguments.** The seed is never put there, both readable through `/proc`, and
    never written to a log, the journal or the worktree.
  - **What the metric must do (ADR-0013, item 6).** A metric with random inputs derives them from the seed, and the
    code it measures must not be able to recover it: code that knows the seed can rebuild the inputs instead of
    processing them. So the metric:
    - makes itself non-dumpable before it drains its standard input (a wrapper such as `bench/nocache.sh` that
      `exec`s it holds the same pipe, which is then empty);
    - runs the code under test only in child processes that never held the seed;
    - never prints the seed;
    - uses a generator whose output reveals neither the seed nor its state (a keyed hash in counter mode).

    `compression-random`'s `bench/evaluate.py` shows how. To run it by hand, take its input from a terminal or
    `/dev/null` and it draws its own seed.
  - **The sandbox is part of the guarantee.** With it, each command has its own PID namespace, so the engine and the
    other lanes are out of sight; without it there is no guarantee.
- **Proposal:** measured candidates are proposed one at a time, in arrival order; `best` only advances with
  `git update-ref <ref> <new> <old>` (CAS).
  - **`best` did not move** since the attempt started: the candidate is kept if it beats `best` by `min_delta`
    (`via: direct`), otherwise discarded.
  - **`best` moved** (another lane kept something meanwhile): the candidate's change is replayed onto the new best with
    a three-way merge on git objects (`git merge-tree --write-tree`; needs git ≥ 2.40), and the combination is
    **measured again** (metric, then `goal.verify`) while other lanes keep proposing (`goals.candidate_rebased`). At
    most 3 replays per attempt.
  - **Conflict** (both changed the same lines) or a combination that is not better: the candidate as it was measured
    is compared with the current best. If it still beats it, it is kept as a new commit on top of `best` with exactly
    the measured tree (`via: replaced`); otherwise it is discarded (`rebase_conflict` or `not_better`).
  - A candidate that fails `goal.verify` on its own tree while `best` has moved is still combined with the new best,
    which may hold what it lacked (another lane's fix); only the combination can then be kept.
  - When both the combination and the candidate alone beat `best`, the better one is kept. `best` is always a linear
    chain of measured (and verified) commits.
  - With `goal.metric.paired`, "beats" means: beats its base and the current best, each measured on the option's own
    seeds; between a combination and the candidate alone, the larger gain over the current best wins.

### Adaptive cooperation

Set `graph.adaptive` to `true` to opt in. Existing plans keep the full DAG. An adaptive goal requires
one sandboxed lane, a command metric and a verifier. Graph patches are disabled. Use a read-only
analysis fork, one writing author, a read-only review fork, then an integration node that continues
the author. The allowed numbers of analysts and reviewers are (1, 1), (3, 1) and (7, 2).
Each fork joins directly at the next writer. The graph validator rejects extra nodes, commands,
edges and continuations. Reserve at least two turns per session and one warm slot per team member.

For example, use this graph with declared roles `analysis`, `author` and `review`.

```json
{
  "adaptive": true,
  "lanes": 1,
  "nodes": [
    {"id":"idea", "role":"analysis", "access":"read", "task":"Propose a testable improvement."},
    {"id":"edit", "role":"author", "access":"write", "task":"Implement the strongest idea."},
    {"id":"check", "role":"review", "access":"read", "task":"Review the changes."},
    {"id":"integrate", "continue":"edit", "access":"write", "task":"Address review findings."}
  ],
  "edges": [["idea","edit"],["edit","check"],["check","integrate"]]
}
```

- The first attempt uses three agents. A discard or failure increases the requested size by
  one step along 1, 3, 5 and 10, up to the graph capacity. A kept attempt with an applied review
  requests three. An applied analysis in a larger team reduces its size by one step. Other successes
  return to the author alone. Reader cooldowns can reduce the actual size. The author still waits for availability.
- Reader worktrees are mounted read-only. The author renews before editing if there is no room for
  the integration turn. A review skips integration only when **every** selected reviewer returns
  exactly the JSON object `{"verdict":"approve","issues":[]}`. Unclear or missing decisions keep
  integration. The usual protected paths, measurements, verification, repairs and confirmation remain in force.
- While an improving candidate undergoes verification, an existing analyst can research the next
  hypothesis. Both callbacks finish before another write. This can add up to a 45-second analysis
  budget, subject to the analyst timeout. A failed forecast cannot veto verification. Only a kept
  candidate carries its forecast forward. There is no forecast on a repair or known final attempt.
- The author reports applied predecessor IDs in a final `{"used":["idea"]}` line. Treat these as
  self-reports. The journal records team selection, per-profile turns, time, tokens, failures and
  attributed suggestions alongside the independently measured result. A speculative turn has
  `speculative: true`. The checkpoint stores the last 12 completed attempt records in `cooperation`.
  The last three, without accounting details, are passed to subsequent agents as untrusted data.
  A changed spec clears this memory. Recovery of older runs defaults to an empty array.

## 2. When the loop stops

Only for one of these reasons:

| Reason | Final state | Exit code |
|---|---|---|
| Goal reached: metric target hit and verification passed (`loop.stop_on_goal`, default `true`); the other lanes' work in progress is cancelled | `goal_met` | 0 |
| Owner's request: `zabotctl goal stop <run>`, Ctrl+C, `SIGTERM`, `systemctl --user stop …` | `stopped` | 3 |
| Limit declared by the developer (`loop.max_iterations` attempts per lane, once every lane has used them; `loop.max_hours`) | `limit_reached` | 4 |
| Setup failure (invalid repository, missing base, metric that does not work on the baseline) | `setup_failed` | 2 |

**Errors never end the loop.**
- **Agent crashes:** retry (`node_retries`) with the role's next agent, and exponential cooldown (`failure_cooldown_s`).
- **Quota exceeded:** cooldown of `quota_cooldown_s` and rotation to another account or provider.
- **Stuck turn:** cancelled at `turn_timeout_s` and swapped.
- **Full context:** session renewed every `session_max_turns` turns.
- **Attempts with no valid candidate:** increasing wait for that lane (`backoff_s`, counted per lane; a stop does not
  count). The other lanes go on.
- **Turn out of time on a writing node:** if the turn left changes in the worktree, they go straight to measurement
  (`resilience.salvage_on_timeout`, default on, event `goals.node_salvaged`) instead of being thrown away; the metric
  and `goal.verify` decide whether they stay, and a kept candidate is credited to the agent whose turn timed out
  (`agents` in `goals.candidate_kept`). If it left nothing, another agent of the role retries the node; with no
  other agent available, the attempt fails as `node_failed` and nothing is reported as salvaged.
- **No progress:** after 3, 6, 12, 24… iterations without improvement (one iteration is worth `graph.lanes` finished
  attempts) the engine emits `goals.stalled` with the
  agents' last summaries, so the owner learns when agents report that the goal cannot be met as specified (for
  example, contradictory tests). The loop does not stop by itself.
- **All agents of a role cooling down:** the lane waits until the first one is back (one timer per lane, no polling).

The loop's memory lives **outside the model**: the best commit, the history, the monitor's notes and the instructions file. That is why switching agent or session loses nothing.

## 3. Roles, models and rotation

`agents` declares the native agent profiles. Each profile has:
- the ACP CLI and arguments;
- the model and the effort;
- the account (`account_dir`).

`roles` says **which model plays which role**, in order of preference:

| `assign` | Behavior |
|---|---|
| `rotate` (default) | Rotation by lane and iteration: `(lane + iteration) mod n`. Provider diversity and balanced quota usage |
| `spread` | Fixed agent per lane (`lane mod n`). Useful for comparing providers side by side |
| `failover` | Always the first available one; the others are backups |

- **Skipping unavailable agents:** with any strategy, the engine skips profiles that are cooling down or have already failed on that node.
- **Warm sessions:** reused across iterations per `(lane, node, profile)`, with an LRU limit of `max_warm_sessions` (ADR-0005).
- **Instructions:** the instructions file is only resent when the session is new or when the file has changed. You can **edit the program while the loop is running**.

## 4. Monitor

Two layers:
- **Deterministic supervisor (always on):** timeout, crashes, quota, wait and resume.
- **Monitor agent (optional, `monitor`):** every `every_minutes` and/or `every_iterations` (one iteration is worth
  `graph.lanes` finished attempts).
  - **Receives:** the goal, the state, the agents' health and the history.
  - **Replies** with a JSON block:

```json
{"notes": "guidance for the next experiments", "lane_hints": ["direction for lane 1", "…"], "restart_sessions": false}
```

- **`notes`:** go into all subsequent prompts.
- **`lane_hints`:** give a direction per lane.
- **`restart_sessions`:** renews the sessions when the agents seem stuck on one path.
- **Limits:** the monitor does **not** stop the loop and does **not** change the goal. Only the owner does that.

## 5. Usage

```bash
# 1) write .zabot/goals/<name>/goal.json and instructions.md in your repository
zabotctl goal validate .zabot/goals/optimize-routes/goal.json

# 2) run it (foreground; logs in the terminal and in <data>/goals/<run>/logs/); isolated with bwrap by default
zabotctl goal run .zabot/goals/optimize-routes/goal.json

# 3) for multi-day runs, run it as a systemd --user unit (survives the terminal)
systemd-run --user --unit zabot-goal-routes --same-dir \
    zabotctl goal run .zabot/goals/optimize-routes/goal.json --run-id routes-1

# follow, stop, resume, clean up
zabotctl goal status routes-1
zabotctl goal stop routes-1 --reason "reviewing the results"
zabotctl goal resume routes-1
zabotctl goal clean routes-1          # removes the lanes' worktrees and branches; keeps best; unsaved work goes to refs/zabot/rescue
git log zabot/goal/routes-1/best      # the result: only measured and verified improvements
```

- **Isolation:** with `bwrap` installed every agent and every command runs in a sandbox (section 6). Without bwrap,
  or with `sandbox.mode: "none"`, the run only starts with `--accept-unsandboxed` (ADR-0010, item 9); then the
  agent's own tools act with your user's permissions, so prefer a dedicated user or VM.
- **Agent commands:** the `command`/`args` fields in the example use the most common ACP adapters (`claude-code-acp`, `codex-acp`, `gemini --experimental-acp`). Adjust them to whatever is installed. `validate` warns when it cannot find the command.

## 6. Isolation (sandbox)

The first step of `zabot-sandbox` (ADR-0003), built on bubblewrap. `sandbox.mode: "auto"` (default) uses it when
`bwrap` is installed; `"bwrap"` requires it; `"none"` disables it and requires `--accept-unsandboxed`.

| What | Agents | Commands (metric, verify, `command` nodes) |
|---|---|---|
| Root filesystem | read-only | read-only |
| `/tmp`, `/var/tmp`, `/run/user/<uid>` | private, empty | private, empty |
| Home (`sandbox.hide_home`, default on) | empty tmpfs; only the agent's own state (e.g. `~/.local/share/opencode`, `~/.claude`), its install dir, `~/.gitconfig` and the listed paths are visible | empty tmpfs; `~/.gitconfig` and the listed paths |
| Toolchains in the home (`sandbox.toolchains`, default on) | read-only: pyenv, uv, pipx, nvm, volta, bun, deno, pnpm, cargo, rustup, go, sdkman, mise, asdf, rbenv, `~/.local/bin`, and home dirs on `PATH` | same |
| Writable | the lane's worktree, the agent's state dirs, `account_dir`, `sandbox.writable`, `sandbox_writable` of the profile | the lane's worktree, `sandbox.writable` |
| Network | on (`sandbox.agent_network`): agents talk to the model provider | off (`sandbox.command_network`, default false) |
| PID/IPC/UTS/cgroup namespaces | own | own |
| Environment | socket and credential variables removed (`DISPLAY`, `WAYLAND_DISPLAY`, `DBUS_SESSION_BUS_ADDRESS`, `SSH_AUTH_SOCK`, keyring…) | same |

Other guarantees that do not depend on the agent (INV-08):
- **git is hardened:** the engine runs git with `core.fsmonitor=false`, `core.hooksPath=/dev/null`,
  `protocol.file.allow=never`, and diffs with `--no-ext-diff --no-textconv`; before committing, resetting or measuring
  a lane it checks that the worktree's `.git` link still points at this repository. Change detection does not depend
  on the owner's git settings either (`core.trustctime=true`, `core.checkStat=default`, `core.ignoreStat=false`):
  otherwise a file rewritten with its old size and modification time could look unchanged.
- **The model is pinned:** the engine asks the agent for the profile's model and refuses the session if the agent does
  not offer it (it never silently falls back to the agent's default model).
- **Protected paths** (`workspace.protected`, `.zabot/` always) hold exactly the measured commit's content before
  every metric command and verification run: changed tracked files are restored and untracked and git-ignored files are
  removed, so a planted file (a bytecode cache next to a protected source, …) cannot reach the measurement (section 1).
  Only protected paths are cleaned this way. An ignored file elsewhere can still shadow a module: under
  `python3 -m unittest` a sourceless `unittest.pyc` in the project root wins over the standard library. So a metric
  or verification that could load one must keep it out itself. The Python benchmark scenarios do this with
  `bench/nocache.sh` ([`bench/goals/README.md`](../../bench/goals/README.md)).
- **No binary files by default** (`workspace.binary_files: "reject"`): a candidate that adds or changes a file git
  sees as binary is discarded before measurement (`binary_rejected`). In the benchmarks an agent compiled a C
  extension and committed the `.so`, which Python imported instead of the reviewed `.py`. Set `"allow"` for goals
  whose output really is binary.

## 7. Observability

- **`goals.turn_finished`** is emitted for every agent turn (implementation, monitor, judge) with the profile, the
  model, the result, `duration_ms`, `first_event_ms`, `first_text_ms`, `tool_calls` and the token usage reported by
  the agent (`input_tokens`, `output_tokens`, `thought_tokens`, `cached_read_tokens`). `zabotctl goal status` shows
  per-agent totals.
- **Reason codes:** `goals.lane_failed` and `goals.candidate_discarded` carry a stable `kind` next to the human
  `reason` (which is PT-BR product text): `setup_failed`, `no_agent`, `node_failed`, `command_failed`, `stopped`,
  `no_changes`, `git_failed`, `protected_restore_failed`, `metric_failed` (also a paired reference that could not be
  measured), `verify_failed`, `cas_conflict` (`best` moved outside the engine), `not_better`, `binary_rejected`,
  `rebase_conflict`, `unconfirmed`.
- **Paired measurement:** `goals.reference_measured` records every reference (`against`: `base` or `best`) with the
  candidate's value, the reference's value and `seeds_digest` (SHA-256 of the decimal seeds joined by `,`; equal
  digests mean the same inputs, and the seeds themselves are never journaled); `goals.candidate_kept` and
  `goals.candidate_discarded` carry `reference_metric`.
- **Attempts:** `goals.iteration_started` and `goals.iteration_finished` come in pairs, one per lane attempt, with
  `lane`; `goals.candidate_kept` says how the candidate entered `best` (`via`: `direct`, `rebased`, `replaced`) and
  `goals.candidate_rebased` records each replay onto a newer best.
- **Owner alerts:** `goals.stalled` (no progress) and `goals.node_salvaged` (partial work measured after a timeout).
- **History:** each lane's summary (results table, history in the prompt, commit message) is taken from the end of the
  agent's answer, where the prompt asks for a short summary.
- **Prompt rules:** every writing node is told to improve the task's code and not the measurement, and every node gets
  its time budget (`resilience.turn_timeout_s`). Both rules come from the benchmarks below.

## 8. Run files

In `$ZABOT_DATA_DIR` or `~/.local/share/zabot-orq`, under `goals/<run_id>/` (never in the zabot 0.6.x directory, INV-12):

| File | Contents |
|---|---|
| `run.json` | Snapshot for resuming: state, best, each lane's iteration and backoff (`lanes`), statistics (`attempts`…), monitor notes, agent health, recent history |
| `journal.jsonl` | `goals.*` events ([`events.yaml`](../ai/events.yaml)), one per line, with `seq` |
| `results.tsv` | One line per candidate: iteration, lane, agents, commit, metric, outcome, summary |
| `spec.json` | Copy of the spec used, excluding agent environments |
| `logs/engine.log` | What the engine did |
| `logs/agents/*.log` | Prompts, replies and stderr of each session |
| `logs/iter-N/lane-K-*.log` | Command output of lane K's iteration N (metric, verify, `command` nodes; `*-rebase<n>` for a re-measured combination, `*-confirm` for a goal confirmation, `*-repair<n>` for a candidate measured again after its n-th repair turn; paired references: `metric*-ref` for the base, `metric-best<n>` for the current best) |
| `lanes/<k>/` | The lanes' worktrees |
| `heartbeat.json` | Last live process heartbeat and PID, every five seconds |
| `report.json` | Final status, units, elapsed and mean wall time, best result and aggregate usage |
| `control/stop` | Stop request (written by `zabotctl goal stop`, watched via inotify) |

### Long-running checkpoints

The CLI commands `goal`, `rsi` and `research` support `pause ID` as a graceful stop with exit 3.
Use `resume ID` to continue and `status ID --json` to check `heartbeat_ms`, `deadline_ms`,
`remaining_ms` (when limited) and cumulative `usage`. A saved heartbeat is historical after exit.
The wall budget includes downtime. An expired budget returns 4 before another turn.
The timer rechecks the absolute deadline in intervals of at most an hour, including budgets longer
than the range of a single Qt timer. Use `loop.attempt_timeout_s` or RSI `limits.wave_timeout_s`
to stop on a stuck unit. Both are optional and default to zero. Per-turn timeout and quota cooldown
remain independent of these watchdogs.

A single writer holds the run lock through cleanup. Each atomic snapshot stores the committed
byte lengths of the synced journal and TSV and the next sequence number. Recovery discards an
uncommitted suffix and refuses a shortened committed file. The best-candidate Git update records
its intent before compare-and-swap. A resumed writer checks the actual ref before crediting a result.
Interrupted goal attempts close once and the next attempt uses the saved best. A crash can require
another ACP call or verification. Keep commands idempotent because external side effects and
unreported usage cannot be reconstructed from a filesystem checkpoint.

Turn usage includes input, output, thought, cache reads and writes and agent time. Native total
tokens take precedence. The fallback sums separate categories. USD amounts from ACP and API-equivalent
catalog estimates stay separate. Estimation bills cache writes as input, reads at the cache rate and
thought tokens as output. Missing quotes and missing usage increment `unpriced_turns` and
`unmetered_turns`. Repair and retry counters with the `recovery_` prefix are a subset of totals.
Snapshots and events redact common credential fields and bearer strings. Launch settings that
would persist recognizable credentials in a resumable RSI or research config are rejected.
Use the agent's own credential store. Avoid credentials in commands, arguments or output.
Text logs retain up to 1 MiB plus one rotated copy per file. Every five minutes, a running engine trims its own logs directory to 64 MiB and 1,024 files. The journal and TSV retain full history.
The artifact API allows up to 1 MiB per item, 4,096 entries and 256 MiB per run.

## 9. Spec reference

The full shape is in [`goal-spec.schema.json`](../protocol/schemas/goal-spec.schema.json). The annotated example is in [`docs/examples/optimization-goal/`](../examples/optimization-goal/goal.json): a routing heuristic search with 3 lanes, cross-review and a monitor.

| Field | Default | Purpose |
|---|---|---|
| `instructions` | — | The researcher's program in Markdown, re-read on every iteration |
| `goal.metric` | — | `command` + `pattern` (regex, last match) or `judge` (role); `direction`; `target`; `min_delta` |
| `goal.metric.baseline` | `required` | `optional` lets a run start when the baseline cannot be measured |
| `goal.metric.samples` / `aggregate` | `1` / `median` | Run the metric command several times and aggregate (`median`, `min`, `max`, `mean`); for noisy metrics |
| `goal.metric.confirm_samples` | `0` (off) | Fresh runs that must confirm a candidate that meets the target before the goal is met; needs `target`, command metrics only |
| `goal.metric.paired` | `false` | Compare each candidate only with a reference measured on the candidate's own seeds (the seed on the metric's standard input); doubles the metric runs; command metrics only (ADR-0013) |
| `goal.verify` | — | Gate: an improvement is kept only if the command exits with 0 |
| `goal.verify.repair_turns` | `0` (off) | Repair turns (0–3) for a candidate that improves but fails the gate; needs a writing agent node (ADR-0014) |
| `graph.lanes` | 1 | Parallel experiments (1–16), each at its own pace |
| `loop.stop_on_goal` | `true` | `false` keeps improving even after the target |
| `loop.attempt_timeout_s` | 0 (disabled) | Watchdog per lane attempt, at most seven days |
| `loop.max_iterations` / `max_hours` | 0 (no limit) | Optional developer limits; `max_iterations` counts attempts per lane |
| `resilience.*` | see schema | Timeout, retries, session renewal, waits, cooldowns |
| `workspace.protected` | `[".zabot/"]` | Paths the agents may not modify (benchmark, tests, data); before every metric command and verification run they hold exactly the measured commit (no untracked or ignored files) |
| `workspace.binary_files` | `reject` | Discard candidates that add or change binary files |
| `permissions` | `allow` | Automatic answer to ACP permission requests |
| `sandbox.*` | `auto`, home hidden, toolchains on, agent network on, command network off | Isolation (section 6) |

## 10. Benchmarks with real agents

`bench/goals/` runs the engine with real native agents over 14 scenarios (speed, heuristics, exact optimum,
compression on fixed and on freshly generated corpora, bug fixing, test-driven implementation, security, refactoring,
judged documentation), several graph structures and instruction versions. Results and lessons:
[`docs/benchmarks/`](../benchmarks/README.md).

## 11. Next steps

| Item | Phase | State |
|---|---|---|
| Full `zabot-sandbox` helper: seccomp, Landlock, cgroups (CPU/memory), network allowlist; `--accept-unsandboxed` goes away | F1 | planned |
| Owner notification of `goals.stalled` / `goals.node_salvaged` (`<data>/goals/alerts.jsonl`, `zabotctl goal status`, `goal_status` hub tool) | F1 | exists (ADR-0015; UI banner in F1/F2) |
| Hub tools `goal_status`/`goal_stop`, to ask "stop the loop" from the chat or orchestrator | F1 | exists (ADR-0015) |
| Step-budgeted turns (`resilience.max_tool_calls`) and optional monitor `graph_patch` (`monitor.allow_graph_patch`) | F1 | exists (ADR-0015) |
| Journal imported into `ev_events` (F0 store) | F0 | planned |
| Runs screen (EXT-1) and per-lane changes panel (EXT-2) | F1/F2 | planned |
| Execution inside `zabotd`, without a terminal | F2 | planned |
