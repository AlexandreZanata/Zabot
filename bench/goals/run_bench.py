#!/usr/bin/env python3
"""Continuous-goal benchmark with real native agents (ADR-0010).

Runs the matrix scenario x structure (graph/roles/models) x instruction version x repetitions.
Every run gets its own repository and ZABOT_DATA_DIR. Writes one summary per run to runs.jsonl,
every agent turn to turns.jsonl, and keeps the raw data in <out>/raw/<run>/ (never publish it).

Before the batch starts, every real profile the batch uses gets one cheap turn (the quota probe); runs that use a
profile answering with a quota error are skipped, since they would only wait out cooldowns until their time limit.

Examples:
    python3 -I bench/goals/run_bench.py --zabotctl build/zabotctl --out /tmp/bench/r0 \\
        --scenario primes --structure solo:ds --structure solo:muse --instructions v0 --parallel 2
    python3 -I bench/goals/run_bench.py ... --scenario routes --structure graph --stop-after 120 --resume
"""

import argparse
import collections
import concurrent.futures as cf
import datetime as dt
import hashlib
import json
import os
import queue
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
import uuid

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
FAKE = os.path.join(ROOT, "tests", "fakes", "fake_acp_agent.py")
SCENARIOS = os.path.join(HERE, "scenarios")
LOCK = threading.Lock()

DEFAULT_RESILIENCE = {"turn_timeout_s": 600, "node_retries": 2, "session_max_turns": 12, "backoff_s": [5, 30, 120],
                      "quota_cooldown_s": 300, "failure_cooldown_s": 30, "max_warm_sessions": 8}
MAIN = ("ds", "muse")

EXPERIMENT = "Run ONE experiment that moves the goal forward, following the program instructions."

# Same classification as the engine's AgentSlot::looksLikeQuota (src/core/goals/AgentSlot.cpp).
QUOTA_RE = re.compile(r"rate.?limit|usage limit|quota|\b429\b|too many requests|limite de uso|insufficient_quota|"
                      r"credit balance|out of credits|hit your limit", re.IGNORECASE)
PROBE_PROMPT = "Quota check from a benchmark harness: reply with the single word OK. Do not use any tool."


def load_profiles():
    with open(os.path.join(HERE, "profiles.json"), encoding="utf-8") as f:
        profiles = {k: v for k, v in json.load(f).items() if not k.startswith("_")}
    for p in profiles.values():
        if p["command"] == "@python":
            p["command"] = sys.executable
            p["args"] = [FAKE if a == "@fake" else a for a in p["args"]]
            p["sandbox_readable"] = [os.path.dirname(FAKE)]
    return profiles


def profile_spec(p):
    return {k: v for k, v in p.items() if k in ("agent", "command", "args", "model", "effort", "mode", "env",
                                                "sandbox_readable", "sandbox_writable")}


def other(main):
    return "muse" if main == "ds" else "ds"


def structure(name, scen):
    """Return (roles, graph, monitor, extras) for the requested structure."""
    check = scen.get("check", "true")
    implement = {"id": "implement", "role": "researcher", "task": EXPERIMENT}
    monitor = None
    extras = {}

    def review_graph(scout_role, scout_task, implement_node):
        return {"lanes": 2, "nodes": [
            {"id": "explore", "role": scout_role, "access": "read", "task": scout_task},
            implement_node,
            {"id": "review", "role": "reviewer", "access": "read",
             "task": "Review the change (git diff HEAD). List bugs, edge cases and any broken rule. Do not edit files."},
            {"id": "fix", "continue": "implement", "task": "Apply the relevant fixes from the review."},
            {"id": "check", "type": "command", "command": check, "timeout_s": 300}],
            "edges": [["explore", "implement"], ["implement", "review"], ["review", "fix"], ["fix", "check"]]}

    if name.startswith("solo:"):
        p = name.split(":", 1)[1]
        roles = {"researcher": {"agents": [p]}}
        graph = {"lanes": 1, "nodes": [implement]}
        judge = [other(p)] if p in MAIN else ["ds"]
    elif name.startswith("effort:"):
        _, p, level = name.split(":")
        roles = {"researcher": {"agents": [f"{p}-{level}"]}}
        graph = {"lanes": 1, "nodes": [implement]}
        judge = [other(p)]
        extras["effort"] = {f"{p}-{level}": (p, level)}
    elif name == "duel":
        roles = {"researcher": {"agents": ["ds", "muse"], "assign": "rotate"}}
        graph = {"lanes": 2, "nodes": [implement]}
        judge = ["ds", "muse"]
    elif name == "monitor":
        roles = {"researcher": {"agents": ["ds", "muse"], "assign": "rotate"},
                 "monitor": {"agents": ["muse", "ds"], "assign": "failover"}}
        graph = {"lanes": 2, "nodes": [implement]}
        monitor = {"role": "monitor", "every_iterations": 2, "every_minutes": 10}
        judge = ["ds", "muse"]
    elif name == "graph":
        roles = {"researcher": {"agents": ["muse", "ds"], "assign": "spread"},
                 "reviewer": {"agents": ["ds", "muse"], "assign": "spread"}}
        graph = review_graph(
            "researcher",
            "Study the code, the history and the goal. Propose ONE new, concrete hypothesis and explain why it should "
            "improve the metric. Do not edit files.",
            {"id": "implement", "continue": "explore", "task": "Implement the hypothesis with the smallest possible change."})
        judge = ["ds", "muse"]
    elif name == "free-subagents":
        roles = {"scout": {"agents": ["iceman", "savant"], "assign": "rotate"},
                 "researcher": {"agents": ["ds", "muse"], "assign": "rotate"},
                 "reviewer": {"agents": ["ds-free", "muse-free"], "assign": "spread"}}
        graph = review_graph(
            "scout",
            "Read the code and the history and list 3 concrete, different ideas to move the goal forward, most "
            "promising first. Do not edit files.",
            {"id": "implement", "role": "researcher",
             "task": "Pick the best idea from the exploration (or a better one) and run ONE experiment that moves the goal forward."})
        judge = ["ds", "muse"]
    elif name == "free-only":
        # Free models only: scout + implement + review, to see how far the inferior tiers get alone.
        roles = {"scout": {"agents": ["iceman", "savant"], "assign": "rotate"},
                 "researcher": {"agents": ["ds-free", "muse-free"], "assign": "rotate"},
                 "reviewer": {"agents": ["muse-free", "ds-free"], "assign": "spread"}}
        graph = review_graph(
            "scout",
            "Read the code and the history and list 3 concrete, different ideas to move the goal forward, most "
            "promising first. Do not edit files.",
            {"id": "implement", "role": "researcher",
             "task": "Pick the best idea from the exploration (or a better one) and run ONE experiment that moves the goal forward."})
        judge = ["ds-free", "muse-free"]
    elif name == "free-fallback":
        roles = {"researcher": {"agents": ["fake-crash", "ds-free", "muse-free"], "assign": "failover"}}
        graph = {"lanes": 1, "nodes": [implement]}
        judge = ["ds"]
    elif name == "failover":
        roles = {"researcher": {"agents": ["fake-crash", "missing-model", "fake-quota", "ds"], "assign": "failover"}}
        graph = {"lanes": 1, "nodes": [implement]}
        judge = ["muse"]
    else:
        raise SystemExit(f"unknown structure: {name}")
    if "judge" in scen["goal"]["metric"]:
        roles[scen["goal"]["metric"]["judge"]] = {"agents": judge, "assign": "failover"}
    return roles, graph, monitor, extras


def build_spec(scen, structure_name, profiles, args):
    roles, graph, monitor, extras = structure(structure_name, scen)
    used = sorted({a for r in roles.values() for a in r["agents"]})
    agents = {}
    for a in used:
        if a in extras.get("effort", {}):
            base, level = extras["effort"][a]
            agents[a] = dict(profile_spec(profiles[base]), effort=level)
        else:
            agents[a] = profile_spec(profiles[a])
    res = dict(DEFAULT_RESILIENCE)
    if args.turn_timeout:
        res["turn_timeout_s"] = args.turn_timeout
    if args.session_max_turns:
        res["session_max_turns"] = args.session_max_turns
    loop = dict(scen.get("loop", {}))
    loop["pause_s"] = 0
    if args.max_iterations is not None:
        loop["max_iterations"] = args.max_iterations
    if args.max_hours is not None:
        loop["max_hours"] = args.max_hours
    if args.no_stop_on_goal:
        loop["stop_on_goal"] = False
    goal = json.loads(json.dumps(scen["goal"]))  # the scenario's goal is shared by every run of the batch
    if args.verify_repairs and "verify" in goal:
        goal["verify"]["repair_turns"] = args.verify_repairs  # ADR-0014
    spec = {"version": 1, "name": "bench", "instructions": "instructions.md", "project": "../../..",
            "goal": goal, "agents": agents, "roles": roles, "graph": graph, "loop": loop,
            "resilience": res, "permissions": "allow", "workspace": scen.get("workspace", {})}
    if monitor:
        spec["monitor"] = monitor
    return spec


def git_env():
    env = dict(os.environ)
    for k in ("GIT_DIR", "GIT_WORK_TREE"):
        env.pop(k, None)
    return env


def prepare_repo(dest, scenario, instructions, spec):
    shutil.copytree(os.path.join(SCENARIOS, scenario, "project"), dest, ignore=shutil.ignore_patterns("__pycache__"))
    gdir = os.path.join(dest, ".zabot", "goals", "bench")
    os.makedirs(gdir)
    shutil.copy(os.path.join(SCENARIOS, scenario, f"instructions-{instructions}.md"), os.path.join(gdir, "instructions.md"))
    with open(os.path.join(gdir, "goal.json"), "w", encoding="utf-8") as f:
        json.dump(spec, f, indent=2, ensure_ascii=False)
    for cmd in (["init", "-q", "-b", "main"], ["add", "-A"],
                ["-c", "user.name=bench", "-c", "user.email=bench@zabot.invalid", "commit", "-q", "-m", "base"]):
        subprocess.run(["git", *cmd], cwd=dest, env=git_env(), check=True, capture_output=True)
    return os.path.join(gdir, "goal.json")


def descendants(pid):
    """PIDs descending from pid (through /proc)."""
    children = {}
    for d in os.listdir("/proc"):
        if not d.isdigit():
            continue
        try:
            with open(f"/proc/{d}/stat", encoding="utf-8") as f:
                ppid = int(f.read().rsplit(")", 1)[1].split()[1])
            children.setdefault(ppid, []).append(int(d))
        except (OSError, ValueError, IndexError):
            continue
    out, stack = [], [pid]
    while stack:
        p = stack.pop()
        for c in children.get(p, []):
            out.append(c)
            stack.append(c)
    return out


def rss_mb(pid):
    try:
        with open(f"/proc/{pid}/status", encoding="utf-8") as f:
            for line in f:
                if line.startswith("VmRSS:"):
                    return int(line.split()[1]) / 1024
    except OSError:
        pass
    return 0.0


def processes_with(text):
    n = 0
    for d in os.listdir("/proc"):
        if not d.isdigit():
            continue
        try:
            with open(f"/proc/{d}/cmdline", "rb") as f:
                if text.encode() in f.read():
                    n += 1
        except OSError:
            continue
    return n


def host_load():
    """1-minute load average and available memory (MB): the host may be shared, which skews timing metrics."""
    try:
        with open("/proc/loadavg", encoding="utf-8") as f:
            load = float(f.read().split()[0])
        with open("/proc/meminfo", encoding="utf-8") as f:
            avail = next(int(line.split()[1]) for line in f if line.startswith("MemAvailable:")) / 1024
        return load, avail
    except (OSError, ValueError, StopIteration):
        return 0.0, 0.0


def metric_rev(scenario):
    """Short hash of the scenario's measurement (bench/ and tests/ of the project): runs are comparable only when equal."""
    h = hashlib.sha1()
    root = os.path.join(SCENARIOS, scenario, "project")
    for sub_dir in ("bench", "tests"):
        for dirpath, dirs, files in sorted(os.walk(os.path.join(root, sub_dir))):
            dirs[:] = sorted(d for d in dirs if d != "__pycache__")
            for name in sorted(files):
                path = os.path.join(dirpath, name)
                h.update(os.path.relpath(path, root).encode())
                with open(path, "rb") as f:
                    h.update(f.read())
    return h.hexdigest()[:8]


def percentile_s(xs, q):
    xs = sorted(xs)
    return round(xs[min(len(xs) - 1, int(round(q * (len(xs) - 1))))] / 1000, 2) if xs else None


# --- quota probe -------------------------------------------------------------------------------------------------
# Round 2 (2026-12-19) lost 24 minutes per free-tier run: every turn got a quota error and the engine waited out the
# cooldowns until the time limit, as ADR-0010 asks. One short turn per profile before the batch finds that out first.

def load_scenario(scenario):
    with open(os.path.join(SCENARIOS, scenario, "scenario.json"), encoding="utf-8") as f:
        return json.load(f)


def profiles_of(scen, structure_name):
    """Names in profiles.json that a run of this structure uses (effort variants map to their base profile)."""
    roles, _graph, _monitor, extras = structure(structure_name, scen)
    effort = extras.get("effort", {})
    return sorted({effort[a][0] if a in effort else a for r in roles.values() for a in r["agents"]})


class AcpProbe:
    """Just enough of an ACP v1 client for one turn: initialize, session/new, the pinned model, session/prompt."""

    def __init__(self, argv, cwd, env):
        self.proc = subprocess.Popen(argv, cwd=cwd, env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=subprocess.PIPE, start_new_session=True)
        self.inbox = queue.Queue()
        self.stderr = collections.deque(maxlen=40)
        self.text = []
        self.last_id = 0
        self.readers = [threading.Thread(target=self._read_stdout, daemon=True),
                        threading.Thread(target=self._read_stderr, daemon=True)]
        for t in self.readers:
            t.start()

    def _read_stdout(self):
        for line in self.proc.stdout:
            try:
                self.inbox.put(json.loads(line))
            except ValueError:
                continue
        self.inbox.put(None)

    def _read_stderr(self):
        for line in self.proc.stderr:
            self.stderr.append(line.decode("utf-8", "replace"))

    def stderr_tail(self, n=1500):
        return "".join(self.stderr)[-n:]

    def send(self, msg):
        self.proc.stdin.write((json.dumps(msg) + "\n").encode())
        self.proc.stdin.flush()

    def request(self, method, params, deadline):
        """Send a request and return its response; EOFError if the agent exits, TimeoutError at the deadline."""
        self.last_id += 1
        mid = self.last_id
        self.send({"jsonrpc": "2.0", "id": mid, "method": method, "params": params})
        while True:
            try:
                msg = self.inbox.get(timeout=max(0.0, deadline - time.monotonic()))
            except queue.Empty:
                raise TimeoutError(method) from None
            if msg is None:
                raise EOFError(method)
            if "method" in msg:
                self._agent_message(msg)
            elif msg.get("id") == mid:
                return msg

    def _agent_message(self, msg):
        if msg["method"] == "session/update":
            update = msg.get("params", {}).get("update", {})
            content = update.get("content") or {}
            if update.get("sessionUpdate") == "agent_message_chunk" and content.get("type") == "text":
                self.text.append(content.get("text", ""))
        elif "id" in msg:  # the agent asks for a permission or a file: refuse, the probe only wants a reply
            if msg["method"] == "session/request_permission":
                self.send({"jsonrpc": "2.0", "id": msg["id"], "result": {"outcome": {"outcome": "cancelled"}}})
            else:
                self.send({"jsonrpc": "2.0", "id": msg["id"],
                           "error": {"code": -32601, "message": "not available during the quota probe"}})

    def close(self):
        try:
            os.killpg(self.proc.pid, signal.SIGKILL)
        except OSError:
            pass
        self.proc.wait()
        for t in self.readers:
            t.join(2)
        for pipe in (self.proc.stdin, self.proc.stdout, self.proc.stderr):
            try:
                pipe.close()
            except OSError:
                pass


def _probe_turn(acp, profile, cwd, deadline):
    def refused(resp):
        message = resp["error"].get("message", "") if isinstance(resp.get("error"), dict) else str(resp["error"])
        quota = QUOTA_RE.search(message) or QUOTA_RE.search(acp.stderr_tail())
        return ("quota" if quota else "failed"), message[:200]

    resp = acp.request("initialize", {"protocolVersion": 1, "clientInfo": {"name": "zabot-bench-probe", "version": "1"},
                                      "clientCapabilities": {"fs": {"readTextFile": False, "writeTextFile": False},
                                                             "terminal": False}}, deadline)
    if "error" in resp:
        return refused(resp)
    resp = acp.request("session/new", {"cwd": cwd, "mcpServers": []}, deadline)
    if "error" in resp:
        return refused(resp)
    session = resp["result"]["sessionId"]
    model = profile.get("model")
    for option in (resp["result"].get("configOptions") or []) if model else []:
        if option.get("id") != "model" and option.get("category") != "model":
            continue
        if option.get("currentValue") != model:
            # The engine pins the model the same way and refuses an agent that does not offer it.
            if model not in [o.get("value") for o in option.get("options", []) if isinstance(o, dict)]:
                return "model", f"the agent does not offer the model {model}"
            resp = acp.request("session/set_config_option",
                               {"sessionId": session, "configId": option["id"], "value": model}, deadline)
            if "error" in resp:
                kind, message = refused(resp)
                return ("quota" if kind == "quota" else "model"), message
        break
    resp = acp.request("session/prompt", {"sessionId": session, "prompt": [{"type": "text", "text": PROBE_PROMPT}]},
                       deadline)
    if "error" in resp:
        return refused(resp)
    text = "".join(acp.text).strip()
    if len(text) < 600 and QUOTA_RE.search(text):
        return "quota", text[:200]
    stop = resp.get("result", {}).get("stopReason", "end_turn")
    if stop == "refusal":
        return "failed", "the agent refused the prompt"
    return "ok", text[:40]


def probe_profile(profile, timeout_s):
    """One short ACP turn with the profile's agent and model. Returns (kind, detail, seconds), where kind is ok,
    quota, model (the pinned model is not offered), failed, exited or timeout."""
    t0 = time.monotonic()
    deadline = t0 + timeout_s
    cwd = tempfile.mkdtemp(prefix="zabot-probe-")
    env = dict(os.environ, **profile.get("env", {}))
    env["PATH"] = os.path.join(os.path.expanduser("~"), ".local", "bin") + os.pathsep + env.get("PATH", "")
    acp = None
    try:
        acp = AcpProbe([profile["command"], *profile["args"]], cwd, env)
        kind, detail = _probe_turn(acp, profile, cwd, deadline)
    except TimeoutError as e:  # before OSError, of which it is a subclass
        kind, detail = "timeout", f"no answer to {e} within {timeout_s} s"
    except EOFError:
        kind, detail = "exited", "the agent exited"
    except OSError as e:
        if acp is None:
            kind, detail = "failed", f"cannot start {profile['command']}: {e.strerror or e}"
        else:  # BrokenPipeError: the agent exited while we were writing
            kind, detail = "exited", "the agent exited"
    except (KeyError, TypeError, ValueError, AttributeError) as e:
        kind, detail = "failed", f"unexpected answer from the agent ({type(e).__name__}: {e})"
    finally:
        if acp is not None:
            acp.close()
        shutil.rmtree(cwd, ignore_errors=True)
    if kind == "exited":
        tail = acp.stderr_tail()
        kind = "quota" if QUOTA_RE.search(tail) else "exited"
        detail = f"{detail} (code {acp.proc.returncode}): {' '.join(tail.split())[-200:]}".rstrip(": ")
    return kind, detail, round(time.monotonic() - t0, 1)


def probe_profiles(names, profiles, timeout_s):
    """Probe the real profiles among names in parallel. Test profiles (fakes, the missing model) fail on purpose."""
    real = [n for n in names if profiles[n].get("tier") != "test"]
    with cf.ThreadPoolExecutor(max_workers=max(1, len(real))) as pool:
        futs = {n: pool.submit(probe_profile, profiles[n], timeout_s) for n in real}
        return {n: f.result() for n, f in futs.items()}


def drop_exhausted(tasks, uses, probes):
    """Split tasks into (kept, skipped): a run is skipped when any profile it uses answered the probe with quota."""
    exhausted = {n for n, (kind, _detail, _s) in probes.items() if kind == "quota"}
    kept, skipped = [], []
    for task in tasks:
        (skipped if exhausted & set(uses[task[:2]]) else kept).append(task)
    return kept, skipped


def quota_gate(args, profiles, tasks):
    """Probe every real profile the batch uses, report, and return the tasks that can run."""
    uses = {(c, e): profiles_of(load_scenario(c), e) for c, e, _r in tasks}
    names = sorted({n for ps in uses.values() for n in ps})
    probes = probe_profiles(names, profiles, args.probe_timeout)
    if not probes:
        return tasks
    print(f"quota probe: one short turn per profile (timeout {args.probe_timeout} s)", flush=True)
    for n, (kind, detail, secs) in sorted(probes.items()):
        model = profiles[n].get("model", "")
        if kind == "ok":
            print(f"  {n} ({model}): ok in {secs} s", flush=True)
        elif kind == "quota":
            print(f"  {n} ({model}): OUT OF QUOTA after {secs} s, its runs are skipped: {detail}", flush=True)
        else:
            print(f"  {n} ({model}): probe {kind} after {secs} s, its runs go ahead (only a quota error skips "
                  f"them): {detail}", flush=True)
    with open(os.path.join(args.out, "probes.jsonl"), "a", encoding="utf-8") as f:
        for n, (kind, _detail, secs) in sorted(probes.items()):
            f.write(json.dumps({"at": dt.datetime.now().isoformat(timespec="seconds"), "profile": n,
                                "model": profiles[n].get("model", ""), "result": kind, "seconds": secs}) + "\n")
    kept, skipped = drop_exhausted(tasks, uses, probes)
    if skipped:
        print(f"skipping {len(skipped)} of {len(tasks)} runs that use a profile out of quota:", flush=True)
        for c, e, r in skipped:
            print(f"  {c} · {e} · r{r}", flush=True)
    return kept


class Run:
    def __init__(self, args, profiles, scenario, structure_name, rep):
        self.args, self.profiles, self.scenario, self.structure, self.rep = args, profiles, scenario, structure_name, rep
        with open(os.path.join(SCENARIOS, scenario, "scenario.json"), encoding="utf-8") as f:
            self.scen = json.load(f)
        self.label = scenario
        self.metric_rev = metric_rev(scenario)
        if args.hard:
            hard = self.scen.get("hard")
            if not hard:
                raise SystemExit(f"scenario {scenario} has no hard variant")
            # The hard variant tightens the goal: same project, stricter target/description/limits.
            goal = json.loads(json.dumps(self.scen["goal"]))
            goal["description"] = hard["description"]
            goal["metric"].update(hard.get("metric", {}))
            self.scen["goal"] = goal
            self.scen["loop"] = dict(self.scen.get("loop", {}), **hard.get("loop", {}))
            self.label = scenario + "@hard"
        slug = structure_name.replace(":", "-").replace("@", "-")
        self.id = f"{self.label.replace('@', '-')}-{slug}-{args.instructions}-r{rep}-{uuid.uuid4().hex[:6]}"
        self.work = os.path.join(args.work, self.id)
        self.repo = os.path.join(self.work, "repo")
        self.data = os.path.join(self.work, "data")
        self.env = dict(os.environ, ZABOT_DATA_DIR=self.data)
        self.samples = []
        self.stops = []

    def ctl(self, *a, timeout=60):
        return subprocess.run([self.args.zabotctl, "goal", *a], env=self.env, capture_output=True, text=True, timeout=timeout)

    def run_process(self, argv, limit_s, stop_after=None):
        out = open(os.path.join(self.work, f"output-{len(self.stops)}.log"), "a", encoding="utf-8")
        proc = subprocess.Popen(argv, env=self.env, stdout=out, stderr=subprocess.STDOUT, text=True)
        start = time.time()
        requested = None
        while proc.poll() is None:
            now = time.time()
            load, avail = host_load()
            self.samples.append({"t": round(now - start, 1), "rss_mb": round(rss_mb(proc.pid), 1),
                                 "procs": len(descendants(proc.pid)), "load": load, "mem_avail_mb": round(avail)})
            if stop_after is not None and requested is None and now - start >= stop_after:
                requested = time.time()
                if self.args.stop_with == "sigterm":
                    proc.send_signal(signal.SIGTERM)
                else:
                    self.ctl("stop", self.id, "--reason", "benchmark: scheduled stop")
            if now - start > limit_s:
                proc.send_signal(signal.SIGTERM)
                try:
                    proc.wait(60)
                except subprocess.TimeoutExpired:
                    proc.kill()
                break
            time.sleep(2)
        code = proc.wait()
        out.close()
        if requested is not None:
            self.stops.append({"mode": self.args.stop_with, "seconds_to_exit": round(time.time() - requested, 1), "exit_code": code})
        return code

    def execute(self):
        os.makedirs(self.work)
        spec = build_spec(self.scen, self.structure, self.profiles, self.args)
        spec_path = prepare_repo(self.repo, self.scenario, self.args.instructions, spec)
        limit = (spec["loop"].get("max_hours") or 0.5) * 3600 + 600
        t0 = time.time()
        code = self.run_process([self.args.zabotctl, "goal", "run", spec_path, "--run-id", self.id], limit,
                                stop_after=self.args.stop_after)
        if self.args.resume and self.stops:
            code = self.run_process([self.args.zabotctl, "goal", "resume", self.id], limit,
                                    stop_after=self.args.stop_after_resume)
        wall = time.time() - t0
        time.sleep(1)
        leftover = processes_with(os.path.join(self.data, "goals", self.id, "lanes"))
        return self.collect(code, wall, leftover)

    def collect(self, code, wall, leftover):
        rdir = os.path.join(self.data, "goals", self.id)
        state, events = {}, []
        try:
            with open(os.path.join(rdir, "run.json"), encoding="utf-8") as f:
                state = json.load(f)
            with open(os.path.join(rdir, "journal.jsonl"), encoding="utf-8") as f:
                events = [json.loads(line) for line in f if line.strip()]
        except OSError:
            pass

        def ev(t):
            return [e for e in events if e["type"] == f"goals.{t}"]

        start = events[0]["at_ms"] if events else 0
        met = ev("goal_met")
        turns = [dict(e["payload"], at_s=round((e["at_ms"] - start) / 1000, 1)) for e in ev("turn_finished")]
        base = ev("baseline_measured")
        by_profile = {}
        for t in turns:
            pp = by_profile.setdefault(t["profile"], {"model": t.get("model", ""), "turns": 0, "ok": 0, "failures": {},
                                                      "dur_ms": [], "first_event_ms": [], "tokens_in": 0, "tokens_out": 0,
                                                      "tokens_cached": 0, "tokens_thought": 0, "tool_calls": 0})
            pp["turns"] += 1
            if t["result"] == "ok":
                pp["ok"] += 1
                pp["dur_ms"].append(t.get("duration_ms", 0))
                if "first_event_ms" in t:
                    pp["first_event_ms"].append(t["first_event_ms"])
            else:
                pp["failures"][t["result"]] = pp["failures"].get(t["result"], 0) + 1
            pp["tokens_in"] += t.get("input_tokens", 0)
            pp["tokens_out"] += t.get("output_tokens", 0)
            pp["tokens_cached"] += t.get("cached_read_tokens", 0)
            pp["tokens_thought"] += t.get("thought_tokens", 0)
            pp["tool_calls"] += t.get("tool_calls", 0)
        for pp in by_profile.values():
            d, f = pp.pop("dur_ms"), pp.pop("first_event_ms")
            pp["turn_p50_s"], pp["turn_p90_s"] = percentile_s(d, 0.5), percentile_s(d, 0.9)
            pp["first_event_p50_s"] = percentile_s(f, 0.5)
        wins = {}
        for e in ev("candidate_kept"):
            for a in e["payload"].get("agents", []):
                wins[a] = wins.get(a, 0) + 1
        outcome_kinds = {}
        for e in ev("lane_failed") + ev("candidate_discarded"):
            k = e["payload"].get("kind", "unknown")
            outcome_kinds[k] = outcome_kinds.get(k, 0) + 1
        ok_ms = [t.get("duration_ms", 0) for t in turns if t["result"] == "ok"]
        summary = {
            "run": self.id, "scenario": self.label, "metric_rev": self.metric_rev, "structure": self.structure,
            "instructions": self.args.instructions, "engine": self.args.engine_label,
            "rep": self.rep, "at": dt.datetime.now().isoformat(timespec="seconds"),
            "status": state.get("status"), "exit_code": code, "stop_reason": state.get("stop_reason", ""),
            "wall_s": round(wall, 1), "iterations": state.get("iteration"),
            "attempts": state.get("stats", {}).get("attempts"),
            "kept_via": {v: sum(1 for e in ev("candidate_kept") if e["payload"].get("via") == v)
                         for v in ("direct", "rebased", "replaced")},
            "goal_confirmations": {k: sum(1 for e in ev("goal_confirmation") if e["payload"].get("confirmed") == ok)
                                   for k, ok in (("confirmed", True), ("unconfirmed", False))},
            "paired_references": {k: sum(1 for e in ev("reference_measured") if e["payload"].get("against") == k)
                                  for k in ("base", "best")},
            # goal.verify.repair_turns (ADR-0014): the budget, repair turns started, and kept candidates that needed one
            "verify_repairs": {"turns": self.args.verify_repairs, "requested": len(ev("repair_requested")),
                               "kept": sum(1 for e in ev("candidate_kept") if e["payload"].get("repairs"))},
            "kept": state.get("stats", {}).get("kept"), "discarded": state.get("stats", {}).get("discarded"),
            "failed_lanes": state.get("stats", {}).get("failed_lanes"),
            "baseline": base[0]["payload"].get("metric") if base else None,
            "best": (state.get("best") or {}).get("metric"), "target": self.scen["goal"]["metric"].get("target"),
            "direction": self.scen["goal"]["metric"]["direction"],
            "goal_met": bool(met), "time_to_goal_s": round((met[0]["at_ms"] - start) / 1000, 1) if met else None,
            "goal_iteration": met[0]["payload"].get("iteration") if met else None,
            "turns": len(turns), "turns_ok": len(ok_ms),
            "failures_by_kind": {k: sum(1 for t in turns if t["result"] == k) for k in {t["result"] for t in turns} if k != "ok"},
            "turn_p50_s": percentile_s(ok_ms, 0.5), "turn_p90_s": percentile_s(ok_ms, 0.9),
            "first_event_p50_s": percentile_s([t["first_event_ms"] for t in turns if "first_event_ms" in t], 0.5),
            "tokens_in": sum(t.get("input_tokens", 0) for t in turns), "tokens_out": sum(t.get("output_tokens", 0) for t in turns),
            "tokens_cached": sum(t.get("cached_read_tokens", 0) for t in turns),
            "tool_calls": sum(t.get("tool_calls", 0) for t in turns),
            "protected_reverted": len(ev("protected_reverted")),
            # the candidate's own code changed protected files while it was measured (restored before the next run)
            "protected_reverted_in_measurement": sum(1 for e in ev("protected_reverted")
                                                     if e["payload"].get("stage") == "measurement"),
            "outcome_kinds": outcome_kinds,
            "verify_rejections": outcome_kinds.get("verify_failed", 0),
            "no_changes": outcome_kinds.get("no_changes", 0),
            "metric_failures": outcome_kinds.get("metric_failed", 0),
            "failure_reasons": [e["payload"].get("reason", "") for e in ev("lane_failed")][:12],
            "monitor_reviews": len(ev("monitor_reviewed")), "waits": len(ev("wait_scheduled")),
            "wins_by_profile": wins, "by_profile": by_profile,
            "rss_max_mb": max((s["rss_mb"] for s in self.samples), default=0),
            "procs_max": max((s["procs"] for s in self.samples), default=0),
            "procs_left": leftover, "stops": self.stops,
            "salvaged": len(ev("node_salvaged")), "stalled_alerts": len(ev("stalled")),
            "host_load_avg": round(sum(s.get("load", 0) for s in self.samples) / max(1, len(self.samples)), 1),
            "host_load_max": max((s.get("load", 0) for s in self.samples), default=0),
            "host_mem_avail_min_mb": min((s.get("mem_avail_mb", 0) for s in self.samples), default=0),
            "host_cpus": os.cpu_count(),
            "agent_errors": [e["payload"].get("error", "")[:200] for e in ev("agent_failed")][:10],
        }
        raw = os.path.join(self.args.out, "raw", self.id)
        os.makedirs(raw, exist_ok=True)
        for name in ("run.json", "journal.jsonl", "results.tsv"):
            if os.path.exists(os.path.join(rdir, name)):
                shutil.copy(os.path.join(rdir, name), raw)
        if os.path.isdir(os.path.join(rdir, "logs")):
            shutil.copytree(os.path.join(rdir, "logs"), os.path.join(raw, "logs"), dirs_exist_ok=True)
        for f in os.listdir(self.work):
            if f.startswith("output-"):
                shutil.copy(os.path.join(self.work, f), raw)
        with open(os.path.join(raw, "samples.json"), "w", encoding="utf-8") as f:
            json.dump(self.samples, f)
        # Keep the winning change for auditing (metric gaming, hard-coded answers); raw/ is never published.
        best = subprocess.run(["git", "diff", "main", f"zabot/goal/{self.id}/best", "--", ".", ":(exclude).zabot"],
                              cwd=self.repo, env=git_env(), capture_output=True, text=True)
        if best.returncode == 0 and best.stdout:
            with open(os.path.join(raw, "best.diff"), "w", encoding="utf-8") as f:
                f.write(best.stdout)
        with LOCK:
            with open(os.path.join(self.args.out, "runs.jsonl"), "a", encoding="utf-8") as f:
                f.write(json.dumps(summary, ensure_ascii=False) + "\n")
            with open(os.path.join(self.args.out, "turns.jsonl"), "a", encoding="utf-8") as f:
                for t in turns:
                    f.write(json.dumps(dict(t, run=self.id, scenario=self.label, structure=self.structure,
                                            instructions=self.args.instructions), ensure_ascii=False) + "\n")
        if not self.args.keep_work:
            shutil.rmtree(self.work, ignore_errors=True)
        return summary


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--zabotctl", required=True)
    ap.add_argument("--out", required=True, help="results directory (runs.jsonl, turns.jsonl, raw/)")
    ap.add_argument("--work", default="", help="where to create repositories and data (default: <out>/work)")
    ap.add_argument("--scenario", action="append", required=True)
    ap.add_argument("--structure", action="append", required=True)
    ap.add_argument("--instructions", default="v0")
    ap.add_argument("--hard", action="store_true", help="use each scenario's hard variant (stricter target)")
    ap.add_argument("--reps", type=int, default=1)
    ap.add_argument("--parallel", type=int, default=2)
    ap.add_argument("--turn-timeout", type=int, default=0)
    ap.add_argument("--session-max-turns", type=int, default=0)
    ap.add_argument("--verify-repairs", type=int, default=0, choices=range(0, 4),
                    help="goal.verify.repair_turns for scenarios with a verification (ADR-0014; default 0, off)")
    ap.add_argument("--max-iterations", type=int, default=None)
    ap.add_argument("--max-hours", type=float, default=None)
    ap.add_argument("--no-stop-on-goal", action="store_true")
    ap.add_argument("--engine-label", default="", help="label of the zabotctl build under test (e.g. v2), kept in runs.jsonl")
    ap.add_argument("--stop-after", type=float, default=None, help="seconds until the stop request")
    ap.add_argument("--stop-with", choices=["stop", "sigterm"], default="stop")
    ap.add_argument("--resume", action="store_true", help="resume the run after the stop")
    ap.add_argument("--stop-after-resume", type=float, default=None)
    ap.add_argument("--keep-work", action="store_true")
    ap.add_argument("--no-probe", action="store_true",
                    help="do not send the quota probe (one short turn per real profile) before the batch")
    ap.add_argument("--probe-timeout", type=int, default=120, help="seconds for each profile's probe turn")
    a = ap.parse_args()
    a.zabotctl = os.path.abspath(a.zabotctl)
    a.out = os.path.abspath(a.out)
    a.work = os.path.abspath(a.work or os.path.join(a.out, "work"))
    os.makedirs(a.out, exist_ok=True)
    profiles = load_profiles()
    for s in a.scenario:
        if not os.path.exists(os.path.join(SCENARIOS, s, f"instructions-{a.instructions}.md")):
            raise SystemExit(f"scenario {s} has no instructions-{a.instructions}.md")
    tasks = [(c, e, r) for c in a.scenario for e in a.structure for r in range(1, a.reps + 1)]
    if not a.no_probe:
        tasks = quota_gate(a, profiles, tasks)
        if not tasks:
            print("no runs left: every run uses a profile that is out of quota", flush=True)
            return 2
    print(f"{len(tasks)} runs, {a.parallel} in parallel", flush=True)
    with cf.ThreadPoolExecutor(max_workers=a.parallel) as pool:
        futs = {pool.submit(Run(a, profiles, c, e, r).execute): (c, e, r) for c, e, r in tasks}
        for fut in cf.as_completed(futs):
            c, e, r = futs[fut]
            try:
                s = fut.result()
                print(f"[{s['at']}] {s['scenario']} · {e} · r{r}: {s['status']} in {s['wall_s']} s, it {s['iterations']}, "
                      f"best {s['best']} (target {s['target']}), turns {s['turns_ok']}/{s['turns']}, "
                      f"p50 {s['turn_p50_s']} s, failures {s['failures_by_kind']}, outcomes {s['outcome_kinds']}", flush=True)
            except Exception as ex:  # noqa: BLE001
                print(f"ERROR {c} · {e} · r{r}: {type(ex).__name__}: {ex}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
