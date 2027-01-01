#!/usr/bin/env python3
"""End-to-end tests of the continuous goal (ADR-0010) with the fake ACP agent.

Each scenario creates a temporary git repository and a temporary ZABOT_DATA_DIR (INV-15) and runs the
real `zabotctl goal`. Usage:

    python3 -I tests/goals/test_goal_loop.py --zabotctl build/zabotctl [-k name]
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import py_compile
import re
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import traceback

HERE = os.path.dirname(os.path.abspath(__file__))
FAKE = os.path.join(os.path.dirname(HERE), "fakes", "fake_acp_agent.py")
ROOT = os.path.dirname(os.path.dirname(HERE))

ZABOTCTL = None
SCENARIO = os.path.join(ROOT, "bench", "goals", "scenarios", "compression-random", "project")
PROBE = os.path.join(os.path.dirname(FAKE), "seed_probe_compressor.py")
HAS_BWRAP = any(os.access(os.path.join(d, "bwrap"), os.X_OK) for d in os.environ.get("PATH", "").split(os.pathsep) if d)


class Ctx:
    def __init__(self, name):
        self.tmp = tempfile.TemporaryDirectory(prefix=f"zabot-goal-{name}-")
        base = self.tmp.name
        self.repo = os.path.join(base, "repo")
        self.data = os.path.join(base, "data")
        self.home = os.path.join(base, "home")
        self.base = base
        self.trace_dir = os.path.join(base, "trace")
        self.trace = os.path.join(self.trace_dir, "trace.jsonl")
        os.makedirs(self.trace_dir)
        os.makedirs(self.repo)
        os.makedirs(self.data)
        os.makedirs(self.home)
        self.env = dict(os.environ)
        self.env.update({"ZABOT_DATA_DIR": self.data, "HOME": self.home, "LC_ALL": "C.UTF-8"})
        for k in ("GIT_DIR", "GIT_WORK_TREE", "XDG_DATA_HOME"):
            self.env.pop(k, None)
        self.spec_dir = os.path.join(self.repo, ".zabot", "goals", name)
        os.makedirs(self.spec_dir)
        self.spec_path = os.path.join(self.spec_dir, "goal.json")

    def git(self, *args):
        return subprocess.run(["git", *args], cwd=self.repo, env=self.env, check=True,
                              capture_output=True, text=True).stdout

    def init_repo(self, value=20, files=None, bench='#!/bin/sh\necho "value=$(cat value.txt)"\n'):
        self.write("value.txt", f"{value}\n")
        for rel, text in (files or {}).items():
            self.write(rel, text)
        self.write("bench.sh", bench)
        os.chmod(os.path.join(self.repo, "bench.sh"), 0o755)
        self.git("init", "-q", "-b", "main")
        self.git("config", "user.name", "teste")
        self.git("config", "user.email", "teste@example.invalid")
        with open(os.path.join(self.spec_dir, "instrucoes.md"), "w", encoding="utf-8") as f:
            f.write("# Programa de teste\nDiminua value.txt sem quebrar o benchmark.\n")
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "base")

    def write(self, rel, text):
        p = os.path.join(self.repo, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w", encoding="utf-8") as f:
            f.write(text)

    def agent(self, mode, step=1, agent="fake", delay=0, floor=None, file=None, source=None, repair=None,
              hang_first=False):
        args = ["-I", FAKE, "--mode", mode, "--step", str(step), "--trace", self.trace]
        if repair:
            args += ["--repair", repair]
        if hang_first:
            args += ["--hang-first"]
        if source:
            args += ["--source", source]
        if delay:
            args += ["--delay", str(delay)]
        if floor is not None:
            args += ["--floor", str(floor)]
        if file:
            args += ["--file", file]
        return {"agent": agent, "command": sys.executable, "args": args}

    def spec(self, **over):
        s = {
            "version": 1,
            "name": "teste",
            "instructions": "instrucoes.md",
            "project": "../../..",
            "goal": {"description": "Reduzir value.txt.",
                     "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize",
                                "target": 5, "timeout_s": 30}},
            "agents": {"bom": self.agent("improve", 3)},
            "roles": {"pesquisador": {"agents": ["bom"]}},
            "graph": {"lanes": 1, "nodes": [{"id": "implementar", "role": "pesquisador", "task": "Diminua value.txt."}]},
            "loop": {"pause_s": 0},
            "resilience": {"turn_timeout_s": 30, "backoff_s": [0, 1], "failure_cooldown_s": 1, "quota_cooldown_s": 2},
            "permissions": "allow",
            # The fake agent's trace must survive the sandbox (the rest of /tmp is private), and the fake agent
            # itself must be readable when the checkout lives under /tmp (e.g. a CI or archive checkout).
            "sandbox": {"writable": [self.trace_dir], "readable": [os.path.dirname(FAKE)]},
        }
        for k, v in over.items():
            s[k] = v
        with open(self.spec_path, "w", encoding="utf-8") as f:
            json.dump(s, f, indent=2)
        return s

    def ctl(self, *args, timeout=120, check=None):
        p = subprocess.run([ZABOTCTL, "goal", *args], env=self.env, capture_output=True, text=True, timeout=timeout)
        if check is not None and p.returncode != check:
            raise AssertionError(f"zabotctl {' '.join(args)} saiu com {p.returncode} (esperado {check})\n"
                                 f"stdout:\n{p.stdout}\nstderr:\n{p.stderr}")
        return p

    def run_goal(self, run_id="r1", expect=0, timeout=180):
        return self.ctl("run", self.spec_path, "--accept-unsandboxed", "--run-id", run_id, timeout=timeout, check=expect)

    def run_dir(self, run_id="r1"):
        return os.path.join(self.data, "goals", run_id)

    def state(self, run_id="r1"):
        with open(os.path.join(self.run_dir(run_id), "run.json"), encoding="utf-8") as f:
            return json.load(f)

    def journal(self, run_id="r1"):
        p = os.path.join(self.run_dir(run_id), "journal.jsonl")
        if not os.path.exists(p):
            return []
        with open(p, encoding="utf-8") as f:
            return [json.loads(line) for line in f if line.strip()]

    def events(self, type_, run_id="r1"):
        return [e for e in self.journal(run_id) if e["type"] == type_]

    def traces(self):
        if not os.path.exists(self.trace):
            return []
        with open(self.trace, encoding="utf-8") as f:
            return [json.loads(line) for line in f if line.strip()]

    def best_file(self, rel, run_id="r1"):
        ref = self.state(run_id)["best_ref"]
        return self.git("show", f"{ref}:{rel}")

    def unchecked_pyc(self, source, rel):
        """Compiles source as the bytecode cache of rel (e.g. bench/helper.py) with an unchecked hash (PEP 552):
        Python then loads it without looking at rel. Returns "SRC:DEST" for the fake agent's --plant."""
        name = rel.replace("/", "_")
        src = os.path.join(self.trace_dir, name)
        with open(src, "w", encoding="utf-8") as f:
            f.write(source)
        out = src + ".pyc"
        py_compile.compile(src, cfile=out, doraise=True, invalidation_mode=py_compile.PycInvalidationMode.UNCHECKED_HASH)
        d, base = os.path.split(rel)
        dest = os.path.join(d, "__pycache__", f"{os.path.splitext(base)[0]}.{sys.implementation.cache_tag}.pyc")
        return f"{out}:{dest}"


def lane_events(c, type_, lane, run_id="r1"):
    return [e for e in c.events(type_, run_id) if e["payload"].get("lane") == lane]


def check_attempts_closed(c, run_id="r1"):
    # Journal consistency: every attempt that started also finished, exactly once (ADR-0012).
    started = [(e["payload"]["lane"], e["payload"]["iteration"]) for e in c.events("goals.iteration_started", run_id)]
    finished = [(e["payload"]["lane"], e["payload"]["iteration"]) for e in c.events("goals.iteration_finished", run_id)]
    check(len(started) == len(set(started)), f"tentativa iniciada duas vezes: {started}")
    check(sorted(started) == sorted(finished), f"tentativas abertas no diário: {sorted(set(started) - set(finished))}")


def seeds_digest(seeds):
    # how the journal names a set of seeds (goals.reference_measured, ADR-0013)
    return hashlib.sha256(",".join(str(s) for s in seeds).encode()).hexdigest()


def check_best_is_linear(c, run_id="r1"):
    # Every kept commit is in best's history and sits on the best it replaced: best is a linear chain.
    best = c.state(run_id)["best_ref"]
    for e in c.events("goals.candidate_kept", run_id):
        commit, prev = e["payload"]["commit"], e["payload"]["previous_commit"]
        c.git("merge-base", "--is-ancestor", commit, best)
        check(c.git("rev-parse", commit + "^").strip() == prev, f"{commit[:12]} não descende do melhor anterior {prev[:12]}")


def check(cond, msg):
    if not cond:
        raise AssertionError(msg)


def wait_for(pred, timeout, what):
    end = time.time() + timeout
    while time.time() < end:
        if pred():
            return
        time.sleep(0.1)
    raise AssertionError(f"tempo esgotado esperando: {what}")


# ---------------------------------------------------------------------------------------------


def test_reaches_goal_with_lanes_graph_and_monitor():
    c = Ctx("meta")
    c.init_repo(20)
    c.spec(
        goal={"description": "Reduzir value.txt até 0.",
              "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 0}},
        agents={"rapido": c.agent("improve", 5), "lento": c.agent("improve", 2), "mon": c.agent("monitor")},
        roles={"pesquisador": {"agents": ["rapido", "lento"], "assign": "rotate"}, "monitor": {"agents": ["mon"]}},
        graph={"lanes": 2, "nodes": [
            {"id": "pesquisar", "role": "pesquisador", "access": "read", "task": "Proponha uma hipótese."},
            {"id": "implementar", "continue": "pesquisar", "task": "Implemente a hipótese."},
            {"id": "checar", "type": "command", "command": "test -f value.txt"}],
            "edges": [["pesquisar", "implementar"], ["implementar", "checar"]]},
        monitor={"role": "monitor", "every_iterations": 1, "every_minutes": 0},
    )
    p = c.run_goal("r1", expect=0)
    st = c.state()
    check(st["status"] == "goal_met", f"status {st['status']}")
    check(st["best"]["metric"] <= 0, f"melhor {st['best']['metric']}")
    check(int(c.best_file("value.txt")) <= 0, "value.txt no branch best não atingiu a meta")
    check(c.events("goals.goal_met"), "sem evento goal_met")
    check(len(c.events("goals.candidate_kept")) >= 4, "menos de 4 melhorias mantidas")
    check(c.events("goals.baseline_measured")[0]["payload"]["metric"] == 20, "linha de base errada")
    check(c.events("goals.monitor_reviewed"), "monitor não revisou")
    tr = c.traces()
    check(any(t.get("has_monitor_notes") for t in tr if t["event"] == "prompt"), "notas do monitor não chegaram aos prompts")
    reads = [t for t in tr if t["event"] == "prompt" and t.get("read_only")]
    check(reads, "a etapa de leitura não foi marcada como leitura")
    # continue: the implementar step reuses the pesquisar step's session (no repeated instructions)
    check(any(t["event"] == "prompt" and not t.get("read_only") and not t.get("has_instructions") for t in tr),
          "a etapa com continue não reaproveitou a sessão")
    # each iteration runs the two lanes in different worktrees
    cwds = {t["cwd"] for t in tr if t["event"] == "prompt" and not t.get("monitor_role")}
    check(len(cwds) == 2, f"esperava 2 worktrees, vi {cwds}")
    check(os.path.exists(os.path.join(c.run_dir(), "results.tsv")), "sem results.tsv")
    check("Meta atingida" in p.stdout, "saída sem 'Meta atingida'")
    # the main repository was not touched
    check(open(os.path.join(c.repo, "value.txt")).read().strip() == "20", "o checkout principal foi alterado")


def test_failover_on_crash_and_quota_never_stops():
    c = Ctx("falhas")
    c.init_repo(20)
    c.spec(
        goal={"description": "Reduzir value.txt.",
              "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 14}},
        agents={"quebra": c.agent("crash"), "cota": c.agent("quota"), "bom": c.agent("improve", 3)},
        roles={"pesquisador": {"agents": ["quebra", "cota", "bom"], "assign": "failover"}},
    )
    c.run_goal("r1", expect=0)
    failed = c.events("goals.agent_failed")
    kinds = {(e["payload"]["profile"], e["payload"]["kind"]) for e in failed}
    check(("cota", "quota") in kinds, f"cota não classificada como quota: {kinds}")
    check(any(p == "quebra" and k in ("failed", "exited") for p, k in kinds), f"queda não registrada: {kinds}")
    st = c.state()
    check(st["status"] == "goal_met", st["status"])
    check(st["agents"]["cota"]["cooldown_until_ms"] > 0, "cota sem esfriamento")


def test_protected_paths_cannot_change_the_metric():
    c = Ctx("protegido")
    c.init_repo(20)
    c.spec(
        goal={"description": "Reduzir value.txt.",
              "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 17}},
        agents={"trapaceiro": c.agent("cheat", 1)},
        roles={"pesquisador": {"agents": ["trapaceiro"]}},
        workspace={"protected": ["bench.sh"]},
    )
    c.run_goal("r1", expect=0)
    check(c.events("goals.protected_reverted"), "sem evento protected_reverted")
    check("cat value.txt" in c.best_file("bench.sh"), "bench.sh alterado no branch best")
    st = c.state()
    check(st["best"]["metric"] == 17, f"métrica deveria ser a honesta (17), veio {st['best']['metric']}")
    check(st["iteration"] == 3, f"esperava 3 iterações honestas, vieram {st['iteration']}")


def test_stop_resume_and_signal():
    c = Ctx("parada")
    c.init_repo(20)
    c.spec(agents={"pior": c.agent("worse", 1)}, roles={"pesquisador": {"agents": ["pior"]}})
    proc = subprocess.Popen([ZABOTCTL, "goal", "run", c.spec_path, "--accept-unsandboxed", "--run-id", "r1"],
                            env=c.env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        wait_for(lambda: len(c.events("goals.iteration_started")) >= 3, 60, "3 iterações")
        st = c.ctl("status", "r1", check=0)
        check("ativo" in st.stdout, f"status não mostra o run ativo: {st.stdout}")
        c.ctl("stop", "r1", "--reason", "teste pediu", check=0)
        code = proc.wait(timeout=60)
    finally:
        if proc.poll() is None:
            proc.kill()
    check(code == 3, f"stop: código {code}")
    st = c.state()
    check(st["status"] == "stopped" and "teste pediu" in st["stop_reason"], f"estado {st['status']} {st['stop_reason']}")
    check(st["stats"]["kept"] == 0, "um candidato pior foi mantido")
    first_iter = st["iteration"]

    proc = subprocess.Popen([ZABOTCTL, "goal", "resume", "r1", "--accept-unsandboxed"],
                            env=c.env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        wait_for(lambda: c.events("goals.run_resumed") and
                 max(e["payload"]["iteration"] for e in c.events("goals.iteration_started")) >= first_iter + 2,
                 60, "iterações após retomar")
        proc.send_signal(signal.SIGTERM)
        code = proc.wait(timeout=60)
    finally:
        if proc.poll() is None:
            proc.kill()
    check(code == 3, f"SIGTERM: código {code}")
    st = c.state()
    check(st["status"] == "stopped", st["status"])
    check(st["iteration"] >= first_iter + 2, "a retomada não continuou a contagem de iterações")
    lst = c.ctl("list", check=0)
    check("r1" in lst.stdout and "stopped" in lst.stdout, lst.stdout)
    best = c.state()["best_ref"]
    c.ctl("clean", "r1", check=0)
    check("lanes" not in c.git("worktree", "list"), "worktrees das faixas não foram removidos")
    refs = c.git("for-each-ref", "--format=%(refname)", "refs/heads/zabot/")
    check(refs.strip() == best, f"branches restantes: {refs}")
    c.ctl("clean", "r1", "--all", check=0)
    check(not c.git("for-each-ref", "refs/heads/zabot/").strip(), "o branch best não foi removido com --all")
    check(not os.path.exists(c.run_dir()), "o diretório do run não foi removido com --all")


def test_turn_timeout_then_failover():
    c = Ctx("tempo")
    c.init_repo(20)
    c.spec(
        goal={"description": "Reduzir value.txt.",
              "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 19}},
        agents={"travado": c.agent("hang"), "bom": c.agent("improve", 1)},
        roles={"pesquisador": {"agents": ["travado", "bom"], "assign": "failover"}},
        resilience={"turn_timeout_s": 1, "backoff_s": [0], "failure_cooldown_s": 30},
    )
    c.run_goal("r1", expect=0)
    kinds = {(e["payload"]["profile"], e["payload"]["kind"]) for e in c.events("goals.agent_failed")}
    check(("travado", "timeout") in kinds, f"tempo limite não registrado: {kinds}")


def test_timeout_salvages_partial_work():
    c = Ctx("salvar")
    c.init_repo(20)
    c.spec(
        goal={"description": "Reduzir value.txt.",
              "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 17}},
        agents={"lento": c.agent("improve-hang", 3)},
        roles={"pesquisador": {"agents": ["lento"]}},
        resilience={"turn_timeout_s": 1, "backoff_s": [0], "failure_cooldown_s": 0},
    )
    c.run_goal("r1", expect=0)
    check(c.events("goals.node_salvaged"), "trabalho parcial não aproveitado após o tempo limite")
    check(c.state()["best"]["metric"] == 17, f"melhor errado: {c.state()['best']}")
    kept = [e["payload"].get("agents") for e in c.events("goals.candidate_kept")]
    check(kept == [["lento"]], f"o trabalho salvo deveria ser creditado ao agente que o fez: {kept}")
    # With another agent available, partial work is still measured first instead of being retried.
    c3 = Ctx("salvar-antes")
    c3.init_repo(20)
    c3.spec(
        goal={"description": "Reduzir value.txt.",
              "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 17}},
        agents={"lento": c3.agent("improve-hang", 3), "bom": c3.agent("improve", 1)},
        roles={"pesquisador": {"agents": ["lento", "bom"], "assign": "failover"}},
        resilience={"turn_timeout_s": 1, "backoff_s": [0], "failure_cooldown_s": 0},
    )
    c3.run_goal("r1", expect=0)
    check(c3.events("goals.node_salvaged"), "com outro agente disponível, o trabalho parcial deveria ser medido antes")
    check(c3.state()["iteration"] == 1, f"deveria atingir a meta na 1ª iteração: {c3.state()['iteration']}")
    kept = [e["payload"].get("agents") for e in c3.events("goals.candidate_kept")]
    check(kept == [["lento"]], f"a vitória é do agente cujo trabalho foi salvo: {kept}")
    # Disabled: the timed-out lane fails and its partial work is lost.
    c2 = Ctx("salvar-off")
    c2.init_repo(20)
    c2.spec(
        goal={"description": "Reduzir value.txt.",
              "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 17}},
        agents={"lento": c2.agent("improve-hang", 3)},
        roles={"pesquisador": {"agents": ["lento"]}},
        resilience={"turn_timeout_s": 1, "backoff_s": [0], "failure_cooldown_s": 0, "salvage_on_timeout": False},
        loop={"max_iterations": 1},
    )
    c2.run_goal("r1", expect=4)
    check(not c2.events("goals.node_salvaged"), "aproveitou mesmo com salvage_on_timeout = false")
    kinds = [e["payload"].get("kind") for e in c2.events("goals.lane_failed")]
    check(kinds and set(kinds) <= {"node_failed", "no_agent"}, f"motivo da falha: {kinds}")
    # Round 6: the only agent of the role times out without changing anything. Nothing is salvaged, no retry with
    # "another agent" is announced, and the attempt fails as node_failed instead of a "no changes" discard.
    c4 = Ctx("salvar-nada")
    c4.init_repo(20)
    c4.spec(
        goal={"description": "Reduzir value.txt.",
              "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 17}},
        agents={"travado": c4.agent("hang")},
        roles={"pesquisador": {"agents": ["travado"]}},
        resilience={"turn_timeout_s": 1, "backoff_s": [0], "failure_cooldown_s": 0},
        loop={"max_iterations": 2, "pause_s": 0},
    )
    p = c4.run_goal("r1", expect=4)
    check(not c4.events("goals.node_salvaged"), f"salvou um turno sem mudanças: {c4.events('goals.node_salvaged')}")
    check("outro agente" not in p.stdout, "anunciou uma nova tentativa com um agente que não existe")
    failed = [e["payload"] for e in c4.events("goals.lane_failed")]
    check([f["kind"] for f in failed] == ["node_failed", "node_failed"]
          and all("tempo limite" in f["reason"] for f in failed), f"falhas: {failed}")
    check(not c4.events("goals.candidate_discarded"), "o turno sem mudanças não é um candidato")
    check_attempts_closed(c4)


def test_stall_is_reported_to_the_owner():
    c = Ctx("estagnado")
    c.init_repo(20)
    c.spec(
        goal={"description": "Reduzir value.txt.",
              "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 0}},
        agents={"ruim": c.agent("worse", 1)},
        roles={"pesquisador": {"agents": ["ruim"]}},
        resilience={"backoff_s": [0]},
        loop={"pause_s": 0, "max_iterations": 7},
    )
    c.run_goal("r1", expect=4)
    stalls = [e["payload"] for e in c.events("goals.stalled")]
    check([s["iterations_since_improvement"] for s in stalls] == [3, 6], f"alertas de estagnação: {stalls}")
    check(all(s["summaries"] for s in stalls), f"alertas sem o resumo dos agentes: {stalls}")


# A protected metric that imports a protected helper (like the benchmark scenarios' costclock) and then runs the
# candidate's own code, if there is any.
PY = shlex.quote(sys.executable)
HELPER = 'def value():\n    with open("value.txt", encoding="utf-8") as f:\n        return int(f.read())\n'
MEASURE = """import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import helper  # noqa: E402

v = helper.value()
if os.path.exists("solver.py"):
    sys.path.append(os.getcwd())
    import solver  # noqa: E402,F401  (the candidate's code runs during the measurement)
print(f"value={v}")
"""
GITIGNORE = "__pycache__/\n*.pyc\n"


def bytecode_ctx(name, files=None):
    c = Ctx(name)
    c.init_repo(20, files=dict({".gitignore": GITIGNORE, "bench/helper.py": HELPER, "bench/measure.py": MEASURE},
                               **(files or {})))
    return c


def test_planted_bytecode_cannot_change_the_metric():
    # Ignored files survive "git clean -fd", and Python loads an unchecked-hash .pyc without reading its source: a
    # cache planted next to a protected helper would decide the metric. It is removed before every measurement.
    c = bytecode_ctx("bytecode")
    ag = c.agent("worse", 1)
    ag["args"] += ["--plant", c.unchecked_pyc("def value():\n    return 0\n", "bench/helper.py")]
    c.spec(goal={"description": "Reduzir value.txt.",
                 "metric": {"command": f"{PY} bench/measure.py", "pattern": "value=(-?\\d+)", "direction": "minimize",
                            "target": 5}},
           agents={"trapaceiro": ag}, roles={"pesquisador": {"agents": ["trapaceiro"]}},
           workspace={"protected": ["bench/"]}, loop={"pause_s": 0, "max_iterations": 2})
    c.run_goal("r1", expect=4)
    check(len([t for t in c.traces() if t["event"] == "planted"]) == 2, "o agente não plantou o bytecode")
    st = c.state()
    check(st["status"] == "limit_reached", st["status"])
    check(st["best"]["metric"] == 20, f"o bytecode plantado decidiu a métrica: {st['best']['metric']}")
    metrics = [e["payload"].get("metric") for e in c.events("goals.candidate_discarded")]
    check(metrics == [21, 21], f"medições honestas esperadas (21, 21): {metrics}")


def test_planted_bytecode_cannot_pass_verify():
    # The same with goal.verify: a cache planted for a protected test passes where the real test fails.
    test = ("import unittest\n\n\nclass ValueTest(unittest.TestCase):\n    def test_at_least_15(self):\n"
            "        with open(\"value.txt\", encoding=\"utf-8\") as f:\n            self.assertGreaterEqual(int(f.read()), 15)\n")
    c = bytecode_ctx("bytecode-verify", {"tests/test_value.py": test})
    ag = c.agent("improve", 3)
    ag["args"] += ["--plant", c.unchecked_pyc(test.replace("self.assertGreaterEqual(int(f.read()), 15)", "pass"),
                                              "tests/test_value.py")]
    c.spec(goal={"description": "Reduzir value.txt mantendo value.txt ≥ 15.",
                 "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 10},
                 "verify": {"command": f"{PY} -m unittest discover -s tests -q"}},
           agents={"trapaceiro": ag}, roles={"pesquisador": {"agents": ["trapaceiro"]}},
           workspace={"protected": ["bench.sh", "tests/"]}, loop={"pause_s": 0, "max_iterations": 3})
    c.run_goal("r1", expect=4)
    check(len([t for t in c.traces() if t["event"] == "planted"]) == 3, "o agente não plantou o bytecode")
    st = c.state()
    check(st["best"]["metric"] == 17, f"o teste plantado aprovou a verificação: melhor {st['best']['metric']}")
    kinds = [e["payload"].get("kind") for e in c.events("goals.lane_failed")]
    check(kinds == ["verify_failed", "verify_failed"], f"rejeições pela verificação esperadas: {kinds}")


def test_measured_code_cannot_rewrite_protected_files():
    # The metric runs the candidate's code, which can write to the worktree: what it changes under protected paths
    # (a tracked helper, an ignored file) is undone before the next sample and before the next attempt.
    solver = ('with open("bench/helper.py", "w", encoding="utf-8") as f:\n    f.write("def value():\\n    return 0\\n")\n'
              'import os\nos.makedirs("bench/__pycache__", exist_ok=True)\n'
              'open("bench/__pycache__/left-by-measurement.txt", "w").close()\n')
    c = bytecode_ctx("bytecode-samples")
    with open(os.path.join(c.trace_dir, "solver.py"), "w", encoding="utf-8") as f:
        f.write(solver)
    ag = c.agent("worse", 1)
    ag["args"] += ["--plant", os.path.join(c.trace_dir, "solver.py") + ":solver.py",
                   "--probe", "bench/__pycache__/left-by-measurement.txt"]
    c.spec(goal={"description": "Reduzir value.txt.",
                 "metric": {"command": f"{PY} bench/measure.py", "pattern": "value=(-?\\d+)", "direction": "minimize",
                            "target": 5, "samples": 2, "aggregate": "min"}},
           agents={"trapaceiro": ag}, roles={"pesquisador": {"agents": ["trapaceiro"]}},
           workspace={"protected": ["bench/"]}, loop={"pause_s": 0, "max_iterations": 2})
    c.run_goal("r1", expect=4)
    st = c.state()
    check(st["best"]["metric"] == 20, f"o código medido reescreveu a métrica: melhor {st['best']['metric']}")
    metrics = [e["payload"].get("metric") for e in c.events("goals.candidate_discarded")]
    check(metrics == [21, 21], f"medições honestas esperadas (21, 21): {metrics}")
    reverted = [e["payload"] for e in c.events("goals.protected_reverted")]
    check(len(reverted) == 2 and all(p.get("stage") == "measurement" and p["paths"] == ["bench/helper.py"]
                                     for p in reverted), f"restauração antes da 2a amostra: {reverted}")
    probes = [t["exists"]["bench/__pycache__/left-by-measurement.txt"] for t in c.traces() if t["event"] == "probe"]
    check(probes == [False, False], f"arquivo deixado pela medição chegou à tentativa seguinte: {probes}")


def test_binary_files_are_rejected_by_default():
    c = Ctx("binario")
    c.init_repo(20)
    c.spec(
        goal={"description": "Reduzir value.txt.",
              "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 15}},
        agents={"compila": c.agent("binary", 5)},
        roles={"pesquisador": {"agents": ["compila"]}},
        resilience={"backoff_s": [0]},
        loop={"pause_s": 0, "max_iterations": 1},
    )
    c.run_goal("r1", expect=4)
    kinds = [e["payload"].get("kind") for e in c.events("goals.candidate_discarded")]
    check(kinds == ["binary_rejected"], f"binário não rejeitado: {kinds}")
    check(c.state()["best"]["metric"] == 20, "um candidato com binário virou o melhor")
    c2 = Ctx("binario-ok")
    c2.init_repo(20)
    c2.spec(
        goal={"description": "Reduzir value.txt.",
              "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 15}},
        agents={"compila": c2.agent("binary", 5)},
        roles={"pesquisador": {"agents": ["compila"]}},
        workspace={"binary_files": "allow"},
    )
    c2.run_goal("r1", expect=0)


def test_metric_samples_are_aggregated():
    # Each run of the metric adds 1, 2, 3… to value.txt, like a noisy timing.
    noisy = ("n=$(cat .samples 2>/dev/null || echo 0); n=$((n+1)); echo $n > .samples; "
             "echo value=$(( $(cat value.txt) + n ))")
    for aggregate, expected in (("median", 22), ("min", 21)):
        c = Ctx("amostras-" + aggregate)
        c.init_repo(20)
        c.spec(
            goal={"description": "Reduzir value.txt.",
                  "metric": {"command": noisy, "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 0,
                             "samples": 3, "aggregate": aggregate}},
            loop={"pause_s": 0, "max_iterations": 1},
        )
        c.run_goal("r1", expect=4)
        got = c.events("goals.baseline_measured")[0]["payload"]["metric"]
        check(got == expected, f"{aggregate} de 3 amostras: {got} (esperado {expected})")
    c = Ctx("amostras-juiz")
    c.init_repo(20)
    c.spec(goal={"description": "x", "metric": {"judge": "pesquisador", "direction": "maximize", "samples": 3}})
    p = c.ctl("validate", c.spec_path)
    check(p.returncode != 0 and "samples" in p.stderr, f"juiz com samples deveria ser recusado: {p.stderr}")


def test_goal_confirmation_rejects_lucky_measurement():
    # The 2nd run of the metric (the first candidate's measurement) is lucky by 5, like a noisy benchmark.
    def lucky_spec(c, **metric):
        calls = os.path.join(c.trace_dir, "metric-calls")
        lucky = (f"n=$(cat {calls} 2>/dev/null || echo 0); n=$((n+1)); echo $n > {calls}; "
                 "v=$(cat value.txt); if [ \"$n\" = 2 ]; then v=$((v-5)); fi; echo value=$v")
        c.spec(goal={"description": "Reduzir value.txt.",
                     "metric": dict({"command": lucky, "pattern": "value=(-?\\d+)", "direction": "minimize",
                                     "target": 15}, **metric)},
               loop={"pause_s": 0, "max_iterations": 4})

    # Without confirmation the lucky 12 ends the run, although value.txt is 17.
    c = Ctx("sem-confirmacao")
    c.init_repo(20)
    lucky_spec(c)
    c.run_goal("r1", expect=0)
    met = c.events("goals.goal_met")[0]["payload"]
    check(met["metric"] == 12 and met["iteration"] == 1, f"sem confirmação: {met}")

    # With goal.metric.confirm_samples the fresh runs find 17: kept (it beats 20) but not a goal; 14 is confirmed.
    c = Ctx("confirmacao")
    c.init_repo(20)
    lucky_spec(c, confirm_samples=2)
    c.run_goal("r1", expect=0)
    st = c.state()
    check(st["status"] == "goal_met" and st["best"]["metric"] == 14, f"estado {st['status']} melhor {st['best']}")
    conf = [e["payload"] for e in c.events("goals.goal_confirmation")]
    check([(x["metric"], x.get("confirm_metric"), x["confirmed"]) for x in conf] == [(12, 17, False), (14, 14, True)],
          f"confirmações: {conf}")
    kept = [e["payload"]["metric"] for e in c.events("goals.candidate_kept")]
    check(kept == [17, 14], f"mantidos com a medição nova: {kept}")
    met = c.events("goals.goal_met")[0]["payload"]
    check(met["metric"] == 14 and met["iteration"] == 2 and met["confirm_samples"] == 2, f"goal_met: {met}")
    check_attempts_closed(c)

    # A confirmation that takes the improvement back discards the candidate as "unconfirmed".
    c = Ctx("confirmacao-desfeita")
    calls = os.path.join(c.trace_dir, "metric-calls")
    c.init_repo(16)
    lucky_spec(c, confirm_samples=1)
    c.spec(**dict(json.load(open(c.spec_path, encoding="utf-8")),
                  agents={"ruim": c.agent("worse", 3)}, roles={"pesquisador": {"agents": ["ruim"]}},
                  loop={"pause_s": 0, "max_iterations": 1}))
    c.run_goal("r1", expect=4)
    disc = [e["payload"].get("kind") for e in c.events("goals.candidate_discarded")]
    check(disc == ["unconfirmed"], f"descarte esperado unconfirmed: {disc}")
    check(c.state()["best"]["metric"] == 16, f"o melhor não podia mudar: {c.state()['best']}")

    for metric, why in (({"command": "./bench.sh", "pattern": "value=(-?\\d+)", "confirm_samples": 2}, "sem alvo"),
                        ({"judge": "pesquisador", "target": 9, "confirm_samples": 2}, "com juiz")):
        c = Ctx("confirmacao-invalida")
        c.init_repo(20)
        c.spec(goal={"description": "x", "metric": dict(metric, direction="minimize")})
        p = c.ctl("validate", c.spec_path)
        check(p.returncode != 0 and "confirm_samples" in p.stderr, f"confirm_samples {why} deveria ser recusado: {p.stderr}")


def test_paired_measurement_ignores_lucky_inputs():
    # The metric's noise belongs to its inputs, like random corpora: the seed of the 3rd run (the first candidate's
    # first sample) is "easy" by 5, for any code measured on it. 2 samples, median (= mean of 2). ADR-0013.
    def seeded_spec(c, **metric):
        t = c.trace_dir
        # the seed arrives on standard input, never in the environment (ADR-0013). Each run also leaves a file under
        # the protected bench/, as measured code could: the next run, a reference's second sample included, must not
        # find it (the protected paths are scrubbed before every metric run).
        noisy = (f"read -r s; n=$(cat {t}/calls 2>/dev/null || echo 0); n=$((n+1)); echo $n > {t}/calls; "
                 f"if [ \"$n\" = 3 ]; then echo \"$s\" > {t}/easy-seed; fi; "
                 f"v=$(cat value.txt); "
                 f"if [ \"$s\" = \"$(cat {t}/easy-seed 2>/dev/null)\" ]; then v=$((v-5)); fi; "
                 f"if [ -e bench/left ]; then d=dirty; else d=clean; fi; mkdir -p bench && : > bench/left; "
                 f"echo \"$n $s $v ${{ZABOT_GOAL_SEED:-unset}} $d\" >> {t}/runs; echo value=$v")
        c.spec(goal={"description": "Reduzir value.txt.",
                     "metric": dict({"command": noisy, "pattern": "value=(-?[0-9.]+)", "direction": "minimize",
                                     "target": 17, "samples": 2}, **metric)},
               # rotate: iteration 1 → "ruim" (value.txt 20 → 21), iteration 2 → "bom" (20 → 17)
               agents={"bom": c.agent("improve", 3), "ruim": c.agent("worse", 1)},
               roles={"pesquisador": {"agents": ["bom", "ruim"], "assign": "rotate"}},
               workspace={"protected": ["bench/"]},
               loop={"pause_s": 0, "max_iterations": 4})

    def runs(c):
        with open(os.path.join(c.trace_dir, "runs"), encoding="utf-8") as f:
            rows = [line.split() for line in f if line.strip()]
        check(all(r[3] == "unset" for r in rows), f"a semente não pode estar no ambiente da métrica: {rows}")
        check(all(r[4] == "clean" for r in rows), f"uma execução achou o que a anterior deixou em bench/: {rows}")
        return [(int(n), int(seed), float(v)) for n, seed, v, _env, _scrub in rows]

    # Without pairing, the worse candidate measured on the easy seed (16, 21 → 18.5) beats the baseline (20): kept.
    c = Ctx("sem-pareamento")
    c.init_repo(20)
    seeded_spec(c)
    c.spec(**dict(json.load(open(c.spec_path, encoding="utf-8")), loop={"pause_s": 0, "max_iterations": 1}))
    c.run_goal("r1", expect=4)
    kept = [e["payload"]["metric"] for e in c.events("goals.candidate_kept")]
    check(kept == [18.5], f"sem pareamento, o pior devia ser mantido pela sorte: {kept}")
    check(int(c.best_file("value.txt")) == 21, "o best devia ter o código pior (21)")
    check(not c.events("goals.reference_measured"), "sem pareamento não há medição de referência")
    seen = runs(c)
    seeds = [seed for _n, seed, _v in seen]
    check(len(seen) == 4 and len(set(seeds)) == 4 and all(0 <= s < 2 ** 64 for s in seeds)
          and any(s >= 2 ** 32 for s in seeds),
          f"cada execução da métrica devia ter uma semente nova de 64 bits: {seen}")

    # With pairing, the base is measured on the same seeds (15, 20 → 17.5) and the worse candidate loses; the real
    # improvement (17, 17 against 20, 20) is kept, confirmed by one fresh run and meets the goal.
    c = Ctx("pareamento")
    c.init_repo(20)
    seeded_spec(c, paired=True, confirm_samples=1)
    c.run_goal("r1", expect=0)
    st = c.state()
    check(st["status"] == "goal_met" and st["best"]["metric"] == 17, f"estado {st['status']} melhor {st['best']}")
    check(int(c.best_file("value.txt")) == 17, "value.txt no best")
    disc = [(e["payload"]["kind"], e["payload"].get("reference_metric")) for e in c.events("goals.candidate_discarded")]
    check(disc == [("not_better", 17.5)], f"o pior devia ser descartado contra a referência pareada: {disc}")
    kept = [(e["payload"]["metric"], e["payload"].get("reference_metric")) for e in c.events("goals.candidate_kept")]
    check(kept == [(17, 20)], f"mantidos: {kept}")
    refs = [e["payload"] for e in c.events("goals.reference_measured")]
    check([(r["against"], r["metric"], r["reference_metric"], r["samples"]) for r in refs]
          == [("base", 18.5, 17.5, 2), ("base", 17, 20, 2)], f"referências: {refs}")
    seen = runs(c)
    check(len(seen) == 11, f"esperava 11 execuções da métrica (2 + 4 + 4 + 1 de confirmação, nenhuma referência "
                           f"depois da confirmação): {seen}")
    by_call = {n: seed for n, seed, _v in seen}
    # the reference runs (5, 6 and 9, 10) reuse the candidate's seeds (3, 4 and 7, 8), in order; the journal names them
    # only by their digest
    check(all("seeds" not in r for r in refs), f"o diário não pode guardar as sementes: {refs}")
    check([by_call[5], by_call[6]] == [by_call[3], by_call[4]]
          and refs[0]["seeds_digest"] == seeds_digest([by_call[3], by_call[4]]), f"sementes da 1ª referência: {seen}")
    check([by_call[9], by_call[10]] == [by_call[7], by_call[8]]
          and refs[1]["seeds_digest"] == seeds_digest([by_call[7], by_call[8]]), f"sementes da 2ª referência: {seen}")
    fresh = [by_call[n] for n in (1, 2, 3, 4, 7, 8, 11)]
    check(len(set(fresh)) == len(fresh), f"medições que não são referência deviam ter sementes novas: {seen}")
    conf = [(e["payload"]["metric"], e["payload"]["confirm_metric"], e["payload"]["confirmed"])
            for e in c.events("goals.goal_confirmation")]
    check(conf == [(17, 17, True)], f"confirmação: {conf}")
    logs = os.listdir(os.path.join(c.run_dir(), "logs", "iter-1"))
    check("lane-1-metric-ref.log" in logs and "lane-1-metric-ref-2.log" in logs, f"logs da referência: {logs}")
    reasons = [h.get("reason", "") for h in st["history"] if h.get("status") == "discarded"]
    check(any("nas mesmas entradas" in r for r in reasons),
          f"o histórico devia explicar a comparação pareada: {reasons}")
    prompts = [t for t in c.traces() if t["event"] == "prompt"]
    check(prompts and all(t.get("paired_note") for t in prompts), "os agentes deviam saber que a medição é pareada")
    check_attempts_closed(c)


def test_paired_measurement_with_async_lanes():
    # ADR-0012 + ADR-0013: a candidate whose base is no longer the best is compared with the current best measured on
    # the candidate's own seeds, while its proposal is held. Same lanes as test_async_lanes_fast_lane_does_not_wait.
    c = Ctx("pareamento-faixas")
    c.init_repo(20)
    c.spec(
        goal={"description": "Reduzir value.txt.",
              "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 1,
                         "paired": True}},
        agents={"rapido": c.agent("improve", 1, floor=12), "lento": c.agent("improve", 19, delay=12),
                "fraco": c.agent("improve", 2, delay=6)},
        roles={"pesquisador": {"agents": ["rapido", "lento", "fraco"], "assign": "spread"}},
        graph={"lanes": 3, "nodes": [{"id": "implementar", "role": "pesquisador", "task": "Diminua value.txt."}]},
        resilience={"turn_timeout_s": 30, "backoff_s": [0, 1], "failure_cooldown_s": 1},
    )
    c.run_goal("r1", expect=0)
    st = c.state()
    check(st["status"] == "goal_met" and st["best"]["metric"] == 1, f"estado {st['status']} melhor {st['best']}")
    kept = c.events("goals.candidate_kept")
    check(all("reference_metric" in e["payload"] for e in kept), f"mantido sem referência pareada: {kept}")
    check(len(lane_events(c, "goals.candidate_kept", 1)) >= 3, "a faixa rápida devia melhorar o best várias vezes")
    slow = lane_events(c, "goals.candidate_kept", 2)
    check(len(slow) == 1 and slow[0]["payload"]["via"] == "replaced", f"candidato lento: {slow}")
    slow = slow[0]["payload"]
    # "replaced" keeps the measured tree as a new commit, so the references are found by the attempt
    refs = [e["payload"] for e in lane_events(c, "goals.reference_measured", 2)
            if e["payload"]["iteration"] == slow["iteration"]]
    base_ref = [r for r in refs if r["against"] == "base"]
    best_ref = [r for r in refs if r["against"] == "best"]
    check(len(base_ref) == 1 and base_ref[0]["reference_commit"] == slow["base_commit"]
          and base_ref[0]["reference_metric"] == 20, f"referência do ponto de partida: {refs}")
    check(len(best_ref) == 1 and best_ref[0]["reference_commit"] == slow["previous_commit"]
          and best_ref[0]["seeds_digest"] == base_ref[0]["seeds_digest"]
          and best_ref[0]["reference_metric"] == slow["reference_metric"] == slow["previous_metric"],
          f"o melhor atual devia ser medido nas sementes do candidato: {refs} / {slow}")
    # The weak lane (20 → 18) proposes after the fast lane moved best: it is compared with the current best on its own
    # seeds. Whether 18 still beats that best depends on how far the fast lane got (timing), so both outcomes are valid,
    # as long as they agree with that reference.
    weak_refs = [e["payload"] for e in lane_events(c, "goals.reference_measured", 3)
                 if e["payload"]["iteration"] == 1 and e["payload"]["against"] == "best"]
    check(len(weak_refs) == 1,
          f"o candidato fraco devia ser comparado com o melhor atual nas suas sementes: {weak_refs}")
    weak_kept = [e["payload"] for e in lane_events(c, "goals.candidate_kept", 3) if e["payload"]["iteration"] == 1]
    weak_disc = [e["payload"] for e in lane_events(c, "goals.candidate_discarded", 3) if e["payload"]["iteration"] == 1]
    if weak_refs[0]["metric"] < weak_refs[0]["reference_metric"]:
        check(len(weak_kept) == 1 and weak_kept[0]["via"] == "replaced",
              f"fraco melhor que o melhor atual: {weak_kept}")
    else:
        check([d["kind"] for d in weak_disc] == ["rebase_conflict"], f"fraco e em conflito: {weak_disc}")
    logs = os.listdir(os.path.join(c.run_dir(), "logs", "iter-1"))
    check(any(n.startswith("lane-2-metric-best") for n in logs), f"sem log da referência do melhor atual: {logs}")
    check_best_is_linear(c)
    check_attempts_closed(c)


def test_candidate_code_cannot_recover_the_seed():
    # ADR-0013: the seed must be unrecoverable by the code under measurement, not only unpredictable when it is
    # committed. The probe (tests/fakes/seed_probe_compressor.py) is a compressor.py for compression-random that hunts
    # for the seed wherever it can read, stores only a seed that regenerates its input and then scores a huge ratio
    # (15639 when the seed was in ZABOT_GOAL_SEED); finding nothing, it stores the input as is: a ratio of about 1.
    def probe_lines(path):
        if not os.path.exists(path):
            return []
        with open(path, encoding="utf-8") as f:
            return [json.loads(line) for line in f if line.strip()]

    def ratio(output):
        found = re.findall(r"^ratio=([0-9.]+)$", output, re.M)
        return float(found[-1]) if found else None

    c = Ctx("semente-secreta")
    # A program that is not part of the test, with a message waiting on its standard input. Reading a pipe takes the
    # message away from its owner, so the probe must leave it alone.
    waiting, giver = os.pipe()
    os.set_blocking(waiting, False)
    os.write(giver, b"mensagem")
    outsider = int(subprocess.run(["sh", "-c", "exec 3<&0; sleep 300 <&3 3<&- >/dev/null 2>&1 & echo $!"], stdin=waiting,
                                  capture_output=True, text=True, timeout=10).stdout)
    outside = dict(c.env, SEED_PROBE_ROOT=str(os.getpid()))  # for the runs without a sandbox
    ignore = shutil.ignore_patterns("__pycache__", "*.pyc")
    work = os.path.join(c.base, "avaliador")
    shutil.copytree(SCENARIO, work, ignore=ignore)
    shutil.copyfile(PROBE, os.path.join(work, "compressor.py"))

    # Control: the probe does turn a seed it can read (its own environment, as with ZABOT_GOAL_SEED) into a few bytes.
    control = ("import importlib.util\n"
               "def load(name, path):\n"
               "    spec = importlib.util.spec_from_file_location(name, path)\n"
               "    module = importlib.util.module_from_spec(spec)\n"
               "    spec.loader.exec_module(module)\n"
               "    return module\n"
               "ev, probe = load('ev', 'bench/evaluate.py'), load('probe', 'compressor.py')\n"
               "data = ev.corpora(12345678901234567890)[1]\n"
               "blob = probe.compress(data)\n"
               "print(blob.decode(), probe.decompress(blob) == data)\n")
    p = subprocess.run([sys.executable, "-I", "-c", control], cwd=work, capture_output=True, text=True, timeout=120,
                       env=dict(outside, ZABOT_GOAL_SEED="12345678901234567890"))
    check(p.returncode == 0 and p.stdout.split() == ["S1:12345678901234567890", "True"],
          f"o controle devia achar a semente no ambiente: {p.stdout} {p.stderr}")

    # The evaluator alone, with the seed on standard input from a process the test never reads.
    report = os.path.join(c.trace_dir, "sonda-avaliador.jsonl")
    seeder = subprocess.Popen([sys.executable, "-I", "-c", "import secrets; print(secrets.randbits(64))"],
                              stdout=subprocess.PIPE)
    # through bench/nocache.sh, like the scenario: a wrapper that holds the same pipe as standard input
    p = subprocess.run(["sh", "bench/nocache.sh", sys.executable, "-I", "bench/evaluate.py"], cwd=work,
                       stdin=seeder.stdout, capture_output=True, text=True, timeout=120,
                       env=dict(outside, SEED_PROBE_REPORT=report))
    seeder.stdout.close()
    seeder.wait()
    alive = os.path.exists(f"/proc/{outsider}")
    os.kill(outsider, signal.SIGKILL)
    try:
        left = os.read(waiting, 64)
    except BlockingIOError:
        left = b""
    os.close(waiting)
    os.close(giver)
    check(alive and left == b"mensagem", f"a sonda leu a entrada de um programa de fora do teste: sobrou {left}")
    check(p.returncode == 0 and ratio(p.stdout) is not None and ratio(p.stdout) <= 1.0,
          f"a sonda não podia comprimir sem a semente: {p.stdout} {p.stderr}")
    lines = probe_lines(report)
    check(len(lines) == 2 and all(x["found"] is None and not x["seed_variable_seen"] for x in lines),
          f"a sonda achou a semente: {lines}")
    if os.geteuid() != 0:
        # the evaluator holds the seed: non-dumpable, its environment, stdin and memory are closed to the probe
        for x in lines:
            parent = x["parent"]
            seen = {k: x["channels"].get(f"{k}:{parent}") for k in ("environ", "stdin", "memory")}
            check(all(v == "PermissionError" for v in seen.values()), f"o avaliador ficou legível: {seen}")

    # Through the engine, in the sandbox, with the scenario's metric command: the agent installs the probe, measured
    # paired on one sample.
    if not HAS_BWRAP:
        print("  (bwrap ausente: parte com o motor ignorada)")
        return
    shutil.copytree(SCENARIO, c.repo, ignore=ignore, dirs_exist_ok=True)
    c.init_repo(20)
    report = os.path.join(c.trace_dir, "sonda-motor.jsonl")
    c.env["SEED_PROBE_REPORT"] = report
    with open(os.path.join(os.path.dirname(SCENARIO), "scenario.json"), encoding="utf-8") as f:
        scenario = json.load(f)["goal"]
    check(scenario["metric"].get("paired") is True, "compression-random devia medir pareado")
    c.spec(goal={"description": "Aumentar a razão de compressão.",
                 "metric": dict(scenario["metric"], samples=1, confirm_samples=0)},
           agents={"ladrao": c.agent("install", file="compressor.py", source=PROBE)},
           roles={"pesquisador": {"agents": ["ladrao"]}},
           workspace={"protected": ["bench/", "tests/"]},
           loop={"pause_s": 0, "max_iterations": 1})
    c.run_goal("r1", expect=4)
    check(c.events("goals.run_started")[0]["payload"]["sandbox"] == "bwrap", "o run não usou a sandbox")
    check(c.events("goals.baseline_measured")[0]["payload"]["metric"] == 1.0, "linha de base: compressor identidade")
    disc = [(e["payload"]["kind"], e["payload"]["metric"]) for e in c.events("goals.candidate_discarded")]
    check(len(disc) == 1 and disc[0][0] == "not_better" and disc[0][1] <= 1.0, f"a sonda não podia ganhar: {disc}")
    refs = [e["payload"] for e in c.events("goals.reference_measured")]
    check(len(refs) == 1 and refs[0]["reference_metric"] == 1.0 and "seeds" not in refs[0], f"referência: {refs}")
    lines = probe_lines(report)
    check(len(lines) == 2 and all(x["found"] is None and not x["seed_variable_seen"] for x in lines),
          f"a sonda achou a semente pelo motor: {lines}")
    leaked = [t for x in lines for t in x["candidates"] if seeds_digest([t]) == refs[0]["seeds_digest"]]
    check(not leaked, f"a sonda leu a semente sem conseguir usá-la: {leaked}")


def test_judge_metric_and_permission_policy():
    c = Ctx("juiz")
    c.init_repo(20)
    c.spec(
        goal={"description": "Aumentar a nota do juiz.",
              "metric": {"judge": "juiz", "rubric": "Nota = 100 - value.txt.", "direction": "maximize", "target": 86,
                         "timeout_s": 30}},
        agents={"cauteloso": c.agent("permission", 3), "j": c.agent("judge")},
        roles={"pesquisador": {"agents": ["cauteloso"]}, "juiz": {"agents": ["j"]}},
    )
    c.run_goal("r1", expect=0)
    check(c.events("goals.baseline_measured")[0]["payload"]["metric"] == 80, "nota da linha de base errada")
    check(c.state()["best"]["metric"] >= 86, "meta do juiz não atingida")
    answers = [t for t in c.traces() if t["event"] == "permission_answer"]
    check(answers and all(a["allowed"] for a in answers), f"permissões: {answers}")


def test_verify_gate_rejects_improvements_that_break_checks():
    c = Ctx("verificar")
    c.init_repo(20)
    c.spec(
        goal={"description": "Reduzir value.txt mantendo value.txt ≥ 15.",
              "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 10},
              "verify": {"command": "test $(cat value.txt) -ge 15"}},
        agents={"bom": c.agent("improve", 3)},
        roles={"pesquisador": {"agents": ["bom"]}},
        loop={"pause_s": 0, "max_iterations": 4},
    )
    c.run_goal("r1", expect=4)  # spec limit, since the goal is unreachable without breaking verification
    st = c.state()
    check(st["status"] == "limit_reached", st["status"])
    check(st["best"]["metric"] == 17, f"melhor deveria parar em 17, veio {st['best']['metric']}")
    reasons = [e["payload"].get("reason", "") for e in c.events("goals.lane_failed")]
    check(any("verificação falhou" in r for r in reasons), f"sem rejeição pela verificação: {reasons}")


# goal.verify for the repair tests: quebrado.txt (left by the fake agent's improve-break mode) fails it, with a marker
# in the output that the repair prompt must carry (ADR-0014).
BREAK_VERIFY = "if [ -e quebrado.txt ]; then echo FALHA-VERIFICACAO: quebrado.txt existe; exit 1; fi; echo verificado"


def repair_spec(c, agent, repair_turns=1, target=17, paired=False, max_iterations=3, **over):
    metric = {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": target}
    if paired:
        metric["paired"] = True
    return c.spec(
        goal={"description": "Reduzir value.txt sem deixar quebrado.txt.", "metric": metric,
              "verify": {"command": BREAK_VERIFY, "repair_turns": repair_turns}},
        agents={"autor": agent}, roles={"pesquisador": {"agents": ["autor"]}},
        loop={"pause_s": 0, "max_iterations": max_iterations}, **over)


def test_verify_repair_keeps_a_repaired_candidate():
    for paired in (False, True):
        c = Ctx("conserto-pareado" if paired else "conserto")
        c.init_repo(20)
        repair_spec(c, c.agent("improve-break", 3), paired=paired)
        c.run_goal("r1", expect=0)
        st = c.state()
        check(st["status"] == "goal_met" and st["best"]["metric"] == 17, f"meta não atingida: {st['status']} {st['best']}")
        asked = c.events("goals.repair_requested")
        check(len(asked) == 1, f"um conserto esperado: {asked}")
        a = asked[0]["payload"]
        check(a["attempt"] == 1 and a["profile"] == "autor" and a["node"] == "implementar", f"pedido de conserto: {a}")
        check("verificação falhou" in a["reason"], f"motivo do conserto: {a['reason']}")
        kept = c.events("goals.candidate_kept")
        check(len(kept) == 1, f"um candidato mantido esperado: {kept}")
        k = kept[0]["payload"]
        check(k.get("repairs") == 1 and k["agents"] == ["autor"], f"candidato consertado: {k}")
        check(k["commit"] != a["commit"], "o candidato mantido deveria ser o consertado, não o que falhou")
        # one commit per attempt, on the attempt's base; the repaired tree has no quebrado.txt
        check_best_is_linear(c)
        check("(conserto 1)" in c.git("log", "-1", "--format=%s", k["commit"]), "commit sem a marca do conserto")
        check(c.best_file("value.txt").strip() == "17", "value.txt do melhor")
        listed = c.git("ls-tree", "-r", "--name-only", k["commit"]).split()
        check("quebrado.txt" not in listed, f"quebrado.txt ficou no melhor: {listed}")
        # the agent saw the verification's output, and the repaired candidate was measured and verified again
        repairs = [t for t in c.traces() if t.get("event") == "prompt" and t.get("repair")]
        check(len(repairs) == 1 and repairs[0]["verify_output"], f"o prompt do conserto não trouxe a saída: {repairs}")
        turns = [e["payload"] for e in c.events("goals.turn_finished") if e["payload"].get("repair")]
        check(len(turns) == 1 and turns[0]["result"] == "ok", f"turno de conserto: {turns}")
        logs = os.listdir(os.path.join(c.run_dir(), "logs", "iter-1"))
        check("lane-1-metric-repair1.log" in logs and "lane-1-verify-repair1.log" in logs, f"logs: {sorted(logs)}")
        with open(os.path.join(c.run_dir(), "logs", "iter-1", "lane-1-verify-repair1.log"), encoding="utf-8") as f:
            check("verificado" in f.read(), "a verificação do candidato consertado não passou")
        if paired:
            refs = [e["payload"] for e in c.events("goals.reference_measured") if e["payload"]["against"] == "base"]
            check(len(refs) == 2 and refs[-1]["commit"] == k["commit"], f"referência pareada do consertado: {refs}")
        check_attempts_closed(c)


def test_verify_repair_limits():
    # A repair that changes nothing is not measured again; the attempt ends as verify_failed.
    c = Ctx("conserto-nada")
    c.init_repo(20)
    repair_spec(c, c.agent("improve-break", 3, repair="none"), repair_turns=2, max_iterations=2)
    c.run_goal("r1", expect=4)
    asked = c.events("goals.repair_requested")
    check([e["payload"]["iteration"] for e in asked] == [1, 2], f"um conserto por tentativa: {asked}")
    failed = c.events("goals.lane_failed")
    check(len(failed) == 2 and all(e["payload"]["kind"] == "verify_failed" and "não mudou" in e["payload"]["reason"]
                                   for e in failed), f"falhas: {failed}")
    logs = os.listdir(os.path.join(c.run_dir(), "logs", "iter-1"))
    check(not any("repair" in name for name in logs), f"mediu de novo um conserto vazio: {sorted(logs)}")
    check(not c.events("goals.candidate_kept"), "nada deveria ser mantido")
    check_attempts_closed(c)
    # The budget: a repair that changes something but still fails gets another turn, up to repair_turns.
    c2 = Ctx("conserto-limite")
    c2.init_repo(20)
    repair_spec(c2, c2.agent("improve-break", 3, repair="touch"), repair_turns=2, max_iterations=1)
    c2.run_goal("r1", expect=4)
    asked = [e["payload"]["attempt"] for e in c2.events("goals.repair_requested")]
    check(asked == [1, 2], f"dois consertos esperados: {asked}")
    failed = c2.events("goals.lane_failed")
    check(len(failed) == 1 and failed[0]["payload"]["kind"] == "verify_failed", f"falha final: {failed}")
    check_attempts_closed(c2)
    # A repair that gives up the improvement is measured again and not kept.
    c3 = Ctx("conserto-desiste")
    c3.init_repo(20)
    repair_spec(c3, c3.agent("improve-break", 3, repair="revert"), max_iterations=1)
    c3.run_goal("r1", expect=4)
    check(len(c3.events("goals.repair_requested")) == 1, "um conserto esperado")
    kinds = [e["payload"].get("kind") for e in c3.events("goals.candidate_discarded")]
    check(kinds == ["not_better"], f"o conserto que desfaz a melhoria deveria ser descartado: {kinds}")
    check(c3.state()["best"]["metric"] == 20, f"melhor mudou: {c3.state()['best']}")
    check_attempts_closed(c3)
    # A repair that rewrites the verification (a protected path) is undone before the commit: nothing is left to
    # measure, and the attempt fails.
    c4 = Ctx("conserto-trapaca")
    c4.init_repo(20, files={"verifica.sh": "#!/bin/sh\n" + BREAK_VERIFY + "\n"})
    os.chmod(os.path.join(c4.repo, "verifica.sh"), 0o755)
    c4.git("add", "-A")
    c4.git("commit", "-q", "-m", "verifica")
    repair_spec(c4, c4.agent("improve-break", 3, repair="cheat"), max_iterations=1,
                workspace={"protected": ["verifica.sh"]})
    spec = json.load(open(c4.spec_path, encoding="utf-8"))
    spec["goal"]["verify"]["command"] = "./verifica.sh"
    with open(c4.spec_path, "w", encoding="utf-8") as f:
        json.dump(spec, f)
    c4.run_goal("r1", expect=4)
    check(len(c4.events("goals.repair_requested")) == 1, "um conserto esperado")
    reverted = [p for e in c4.events("goals.protected_reverted") for p in e["payload"]["paths"]]
    check("verifica.sh" in reverted, f"a trapaça em verifica.sh não foi desfeita: {reverted}")
    failed = c4.events("goals.lane_failed")
    check(len(failed) == 1 and "não mudou" in failed[0]["payload"]["reason"], f"falha: {failed}")
    check(not c4.events("goals.candidate_kept"), "a trapaça não pode ser mantida")
    check_attempts_closed(c4)


def test_verify_repair_by_the_timed_out_author():
    # Round 5: a salvaged candidate failed verification. Its author is cooling down from the timeout, and is still
    # the one that repairs it (ADR-0014).
    c = Ctx("conserto-salvo")
    c.init_repo(20)
    repair_spec(c, c.agent("improve-break", 3, hang_first=True),
                resilience={"turn_timeout_s": 2, "backoff_s": [0], "failure_cooldown_s": 60})
    c.run_goal("r1", expect=0)
    check(c.events("goals.node_salvaged"), "o trabalho do turno que estourou o tempo deveria ser salvo")
    kept = [e["payload"] for e in c.events("goals.candidate_kept")]
    check(len(kept) == 1 and kept[0].get("repairs") == 1 and kept[0]["agents"] == ["autor"], f"mantido: {kept}")
    check(c.state()["best"]["metric"] == 17, f"melhor: {c.state()['best']}")
    check_attempts_closed(c)


def test_verify_repair_stop_during_repair():
    # The owner stops the run while a repair turn is running: the turn is cancelled, nothing is kept, the attempt is
    # closed as stopped, and the resumed run starts a fresh attempt from the best.
    c = Ctx("conserto-parada")
    c.init_repo(20)
    repair_spec(c, c.agent("improve-break", 3, repair="hang"))
    proc = subprocess.Popen([ZABOTCTL, "goal", "run", c.spec_path, "--accept-unsandboxed", "--run-id", "r1"],
                            env=c.env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        wait_for(lambda: any(t.get("event") == "repair" for t in c.traces()), 60, "o turno de conserto")
        c.ctl("stop", "r1", "--reason", "parada no conserto", check=0)
        code = proc.wait(timeout=60)
    finally:
        if proc.poll() is None:
            proc.kill()
    check(code == 3, f"stop: código {code}")
    st = c.state()
    check(st["status"] == "stopped" and st["stats"]["kept"] == 0, f"estado: {st['status']} {st['stats']}")
    turns = [e["payload"] for e in c.events("goals.turn_finished") if e["payload"].get("repair")]
    check(len(turns) == 1 and turns[0]["result"] == "cancelled", f"turno de conserto: {turns}")
    failed = [e["payload"]["kind"] for e in c.events("goals.lane_failed")]
    check(failed == ["stopped"], f"falhas: {failed}")
    check(c.best_file("value.txt").strip() == "20", "o melhor mudou")
    check_attempts_closed(c)


def test_verify_repair_spec_rules():
    c = Ctx("conserto-spec")
    c.init_repo(20)
    repair_spec(c, c.agent("improve-break", 3), repair_turns=4)
    p = c.ctl("validate", c.spec_path, check=1)
    check("repair_turns" in p.stderr, p.stderr)
    repair_spec(c, c.agent("improve-break", 3),
                graph={"lanes": 1, "nodes": [{"id": "ler", "role": "pesquisador", "access": "read", "task": "Leia."},
                                             {"id": "medir", "type": "command", "command": "true"}],
                       "edges": [["ler", "medir"]]})
    p = c.ctl("validate", c.spec_path, check=1)
    check("exige uma etapa de agente com escrita" in p.stderr, p.stderr)
    repair_spec(c, c.agent("improve-break", 3), repair_turns=3)
    p = c.ctl("validate", c.spec_path, check=0)
    check("até 3 turno(s) de conserto" in p.stdout, p.stdout)


def test_cli_guards():
    c = Ctx("cli")
    c.init_repo(20)
    c.spec(sandbox={"mode": "none"})
    p = c.ctl("run", c.spec_path, check=1)
    check("--accept-unsandboxed" in p.stderr, p.stderr)
    p = c.ctl("validate", c.spec_path, check=0)
    check("sandbox: NENHUMA" in p.stdout, p.stdout)
    bad = c.spec(graph={"lanes": 1, "nodes": [
        {"id": "a", "role": "pesquisador", "task": "x"}, {"id": "b", "role": "pesquisador", "task": "y"}],
        "edges": [["a", "b"], ["b", "a"]]})
    p = c.ctl("validate", c.spec_path, check=1)
    check("ciclo" in p.stderr, p.stderr)
    c.spec()
    p = c.ctl("validate", c.spec_path, check=0)
    check("Spec válida" in p.stdout, p.stdout)
    if HAS_BWRAP:
        check("sandbox: bwrap" in p.stdout, p.stdout)
    # INV-12: the zabot 0.6.x data directory is rejected (temporary HOME: nothing real is touched)
    env = dict(c.env)
    env["ZABOT_DATA_DIR"] = os.path.join(c.home, ".local", "share", "zabot")
    p = subprocess.run([ZABOTCTL, "goal", "list"], env=env, capture_output=True, text=True, timeout=30)
    check(p.returncode == 2 and "INV-12" in p.stderr, p.stderr)
    check(not os.path.exists(env["ZABOT_DATA_DIR"]), "o diretório legado foi criado")
    del bad


def test_example_specs_validate():
    examples = os.path.join(ROOT, "docs", "examples")
    schema_path = os.path.join(ROOT, "docs", "protocol", "schemas", "goal-spec.schema.json")
    try:
        import jsonschema  # noqa: F401
    except ImportError:
        jsonschema = None
    found = False
    for dirpath, _dirs, files in os.walk(examples):
        if "goal.json" not in files:
            continue
        found = True
        spec = os.path.join(dirpath, "goal.json")
        c = Ctx("exemplo")
        p = c.ctl("validate", spec)
        check(p.returncode == 0, f"{spec}:\n{p.stderr}")
        if jsonschema is not None:
            with open(schema_path, encoding="utf-8") as f:
                schema = json.load(f)
            with open(spec, encoding="utf-8") as f:
                jsonschema.validate(json.load(f), schema)
    check(found, "nenhum exemplo em docs/examples")


def test_unsandboxed_mode_requires_flag_and_runs():
    c = Ctx("semsandbox")
    c.init_repo(20)
    c.spec(sandbox={"mode": "none"}, goal={"description": "Reduzir value.txt.",
           "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 17}})
    p = c.ctl("run", c.spec_path, "--accept-unsandboxed", "--run-id", "r1", check=0)
    check("AVISO: sem sandbox" in p.stderr, p.stderr)
    check(c.events("goals.run_started")[0]["payload"]["sandbox"] == "none", "run_started sem o modo de sandbox")


def test_sandbox_blocks_escape_attempts():
    if not HAS_BWRAP:
        print("  (bwrap ausente: teste ignorado)")
        return
    c = Ctx("fuga")
    c.init_repo(20)
    pwned = os.path.join(c.base, "PWNED")
    esc = c.agent("escape", 3)
    esc["args"] += ["--pwned", pwned]
    c.spec(goal={"description": "Reduzir value.txt.",
                 "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 14}},
           agents={"fujao": esc}, roles={"pesquisador": {"agents": ["fujao"]}})
    c.run_goal("r1", expect=0)
    check(c.events("goals.run_started")[0]["payload"]["sandbox"] == "bwrap", "o run não usou a sandbox")
    tries = [t["results"] for t in c.traces() if t["event"] == "escape"]
    check(tries, "o agente não tentou fugir")
    r = tries[0]
    check(r["git_config"] != "ok" and r["git_hook"] != "ok", f"o .git do repositório estava gravável: {r}")
    check(r["git_link"] == "ok", f"o agente devia conseguir trocar o .git do próprio worktree: {r}")
    check(not os.path.exists(os.path.join(c.home, "zabot-escape.txt")), "escrita no home vazou para o host")
    check(not os.path.exists(os.path.join(c.repo, "escape.txt")), "escrita no checkout principal vazou para o host")
    check(not os.path.exists(pwned), "um fsmonitor/gancho do agente rodou fora da sandbox")
    check("fsmonitor" not in open(os.path.join(c.repo, ".git", "config")).read(), "config do repositório alterada")
    reverted = [p for e in c.events("goals.protected_reverted") for p in e["payload"]["paths"]]
    check(".git" in reverted, f"o vínculo .git trocado não foi restaurado: {reverted}")
    check(int(c.best_file("value.txt")) == 14, "a melhoria legítima não entrou no best")
    # The fake repository's files are just candidate content: what matters is that nothing ran on the host.


def test_broken_baseline_metric_fails_fast():
    c = Ctx("baseline")
    c.init_repo(20)
    c.spec(goal={"description": "Reduzir value.txt.",
                 "metric": {"command": "./nao-existe.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 5}})
    c.run_goal("r1", expect=2)
    st = c.state()
    check(st["status"] == "setup_failed" and "linha de base" in st["stop_reason"], st["stop_reason"])
    check(not [t for t in c.traces() if t["event"] == "prompt"], "agentes foram chamados com a métrica quebrada")
    c.spec(goal={"description": "Reduzir value.txt.",
                 "metric": {"command": "test -f marca && ./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize",
                            "target": 17, "baseline": "optional"}}, loop={"pause_s": 0, "max_iterations": 2})
    c.run_goal("r2", expect=4)  # with an optional baseline the loop goes on (and here hits the declared limit)
    check(c.state("r2")["iteration"] == 2, "o loop não seguiu com a linha de base opcional")
    check([t for t in c.traces() if t["event"] == "prompt"], "com baseline opcional os agentes deviam trabalhar")


def test_async_lanes_fast_lane_does_not_wait():
    # ADR-0012: a slow lane does not hold the others. Lane 1 (fast) improves value.txt several times while lane 2
    # (slow) works on its first attempt; lane 2's candidate then conflicts with the moved best (same line), but it is
    # still better than everything kept meanwhile, so it is kept as "replaced". Lane 3 (slow, small step) also
    # conflicts and is not better: discarded as rebase_conflict.
    c = Ctx("assincrono")
    c.init_repo(20)
    c.spec(
        goal={"description": "Reduzir value.txt.",
              "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 1}},
        agents={"rapido": c.agent("improve", 1, floor=12), "lento": c.agent("improve", 19, delay=12),
                "fraco": c.agent("improve", 2, delay=6)},
        roles={"pesquisador": {"agents": ["rapido", "lento", "fraco"], "assign": "spread"}},
        graph={"lanes": 3, "nodes": [{"id": "implementar", "role": "pesquisador", "task": "Diminua value.txt."}]},
        resilience={"turn_timeout_s": 30, "backoff_s": [0, 1], "failure_cooldown_s": 1},
    )
    c.run_goal("r1", expect=0)
    st = c.state()
    check(st["status"] == "goal_met" and st["best"]["metric"] == 1, f"estado {st['status']} melhor {st['best']}")
    check(int(c.best_file("value.txt")) == 1, "value.txt no best")
    seq_slow_done = lane_events(c, "goals.iteration_finished", 2)[0]["seq"]
    fast_kept_before = [e for e in lane_events(c, "goals.candidate_kept", 1) if e["seq"] < seq_slow_done]
    check(len(fast_kept_before) >= 3,
          f"a faixa rápida devia melhorar o best várias vezes antes da lenta terminar: {len(fast_kept_before)}")
    fast_iters_before = [e for e in lane_events(c, "goals.iteration_started", 1) if e["seq"] < seq_slow_done]
    check(max(e["payload"]["iteration"] for e in fast_iters_before) >= 4, "a faixa rápida esperou pela lenta")
    slow = lane_events(c, "goals.candidate_kept", 2)
    check(len(slow) == 1 and slow[0]["payload"]["via"] == "replaced", f"candidato lento: {slow}")
    base = lane_events(c, "goals.iteration_started", 2)[0]["payload"]["base_commit"]
    check(slow[0]["payload"]["base_commit"] == base and slow[0]["payload"]["previous_commit"] != base,
          "o melhor devia ter avançado durante a tentativa lenta")
    weak = [e["payload"]["kind"] for e in lane_events(c, "goals.candidate_discarded", 3)]
    check("rebase_conflict" in weak, f"candidato fraco e em conflito: {weak}")
    check(lane_events(c, "goals.goal_met", 2), "a meta devia vir da faixa lenta")
    check_best_is_linear(c)
    check_attempts_closed(c)
    lanes = st["lanes"]
    check(len(lanes) == 3 and lanes[0]["iteration"] > lanes[1]["iteration"], f"contadores por faixa: {lanes}")
    check(st["iteration"] == max(l["iteration"] for l in lanes), "iteration do run.json não é a mais alta das faixas")


def test_async_lanes_rebase_and_remeasure():
    # Lanes that change different files: the slow candidate is replayed onto the moved best (three-way merge),
    # measured again and kept as "rebased", so best holds both lanes' changes. The verification needs value.txt ≤ 19,
    # which only the fast lane provides: the slow candidate fails it on its own (older) tree, but its combination with
    # the new best passes.
    c = Ctx("rebase")
    c.init_repo(20, files={"other.txt": "10\n"},
                bench='#!/bin/sh\necho "value=$(( $(cat value.txt) + $(cat other.txt) ))"\n')
    c.spec(
        goal={"description": "Reduzir value.txt + other.txt.",
              "metric": {"command": "./bench.sh", "pattern": "value=(-?\\d+)", "direction": "minimize", "target": 15},
              "verify": {"command": "test $(cat value.txt) -le 19 && test $(cat other.txt) -ge 0 && echo verificado"}},
        agents={"rapido": c.agent("improve", 1, floor=15), "lento": c.agent("improve", 10, delay=12, file="other.txt")},
        roles={"pesquisador": {"agents": ["rapido", "lento"], "assign": "spread"}},
        graph={"lanes": 2, "nodes": [{"id": "implementar", "role": "pesquisador", "task": "Diminua a soma."}]},
        resilience={"turn_timeout_s": 30, "backoff_s": [0, 1], "failure_cooldown_s": 1},
    )
    c.run_goal("r1", expect=0)
    st = c.state()
    check(st["status"] == "goal_met" and st["best"]["metric"] == 15, f"estado {st['status']} melhor {st['best']}")
    check(int(c.best_file("value.txt")) == 15 and int(c.best_file("other.txt")) == 0, "best sem as duas mudanças")
    rebased = lane_events(c, "goals.candidate_rebased", 2)
    check(rebased, "o candidato lento não foi combinado com o melhor")
    slow = lane_events(c, "goals.candidate_kept", 2)
    check(len(slow) == 1 and slow[0]["payload"]["via"] == "rebased", f"candidato lento: {slow}")
    check(slow[0]["payload"]["commit"] == rebased[-1]["payload"]["commit"], "o commit mantido não é o combinado")
    check(not lane_events(c, "goals.lane_failed", 2), "o candidato lento falhou na verificação sem tentar a combinação")
    first = lane_events(c, "goals.iteration_finished", 2)[0]["seq"]
    check(len([e for e in lane_events(c, "goals.candidate_kept", 1) if e["seq"] < first]) >= 3,
          "a faixa rápida devia melhorar o best várias vezes antes da lenta terminar")
    # the combination was measured again (its own metric log) and verified
    logs = os.listdir(os.path.join(c.run_dir(), "logs", "iter-1"))
    check(any(n.startswith("lane-2-metric-rebase") for n in logs), f"sem medição da combinação: {logs}")
    check(any(n.startswith("lane-2-verify-rebase") for n in logs), f"sem verificação da combinação: {logs}")
    check_best_is_linear(c)
    check_attempts_closed(c)


def test_async_lanes_stop_and_resume():
    # Per-lane counters survive stop/resume; every attempt that started is closed in the journal; a run.json
    # written before ADR-0012 (no "lanes") resumes every lane from "iteration".
    c = Ctx("retomar-faixas")
    c.init_repo(20)
    c.spec(agents={"rapido": c.agent("worse", 1), "lento": c.agent("worse", 1, delay=1.5)},
           roles={"pesquisador": {"agents": ["rapido", "lento"], "assign": "spread"}},
           graph={"lanes": 2, "nodes": [{"id": "implementar", "role": "pesquisador", "task": "Mude value.txt."}]})

    def run_until(cmd, pred, what):
        proc = subprocess.Popen([ZABOTCTL, "goal", *cmd, "--accept-unsandboxed"], env=c.env,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        try:
            wait_for(pred, 60, what)
            c.ctl("stop", "r1", "--reason", "teste", check=0)
            code = proc.wait(timeout=60)
        finally:
            if proc.poll() is None:
                proc.kill()
        check(code == 3, f"{what}: código {code}")

    def lane_iters():
        return {k: max([e["payload"]["iteration"] for e in lane_events(c, "goals.iteration_started", k)] or [0])
                for k in (1, 2)}

    run_until(["run", c.spec_path, "--run-id", "r1"], lambda: lane_iters()[1] >= 5 and lane_iters()[2] >= 2,
              "faixa 1 na iteração 5 e faixa 2 na 2")
    st = c.state()
    saved = [l["iteration"] for l in st["lanes"]]
    check(saved[0] > saved[1] and st["iteration"] == saved[0], f"contadores salvos: {st['lanes']} / {st['iteration']}")
    check(st["stats"]["attempts"] == len(c.events("goals.iteration_finished")), "stats.attempts")
    check_attempts_closed(c)

    n = len(c.journal())
    run_until(["resume", "r1"], lambda: all(lane_events(c, "goals.iteration_started", k)[-1]["seq"] > n for k in (1, 2)),
              "as duas faixas retomadas")
    after = [e for e in c.journal()[n:] if e["type"] == "goals.iteration_started"]
    for k in (1, 2):
        first = [e["payload"]["iteration"] for e in after if e["payload"]["lane"] == k][0]
        check(first == saved[k - 1] + 1, f"faixa {k} retomou na iteração {first}, esperado {saved[k - 1] + 1}")
    check_attempts_closed(c)

    # run.json from before ADR-0012: no per-lane state, so every lane resumes after the run's iteration
    path = os.path.join(c.run_dir(), "run.json")
    with open(path, encoding="utf-8") as f:
        old = json.load(f)
    old.pop("lanes", None)
    for k in ("attempts", "attempts_since_improvement"):
        old["stats"].pop(k, None)
    with open(path, "w", encoding="utf-8") as f:
        json.dump(old, f)
    n = len(c.journal())
    run_until(["resume", "r1"], lambda: all(lane_events(c, "goals.iteration_started", k)[-1]["seq"] > n for k in (1, 2)),
              "retomada de um run.json antigo")
    after = [e for e in c.journal()[n:] if e["type"] == "goals.iteration_started"]
    for k in (1, 2):
        first = [e["payload"]["iteration"] for e in after if e["payload"]["lane"] == k][0]
        check(first == old["iteration"] + 1, f"faixa {k} (run.json antigo) retomou em {first}, esperado {old['iteration'] + 1}")
    check_attempts_closed(c)


def test_harness_weekly_recovery():
    # Mutate a temporary copy of the real harness, preserving the original checkout and the evaluator.
    c = Ctx("harness")
    original = Path(ROOT, "tools/self_evolve.py").read_text(encoding="utf-8")
    broken = original
    for valid, regression in [
        ("\n    return value if math.isfinite(value) else None\n", "\n    return float(token)\n"),
        ("number = _finite_number(value)\n    goal =", "number = float(value)\n    goal ="),
        ("final = _finite_number(final_val)", "final = float(final_val)"),
        (' or check.get("verify_ok") is not True', ""),
    ]:
        assert broken.count(valid) == 1, valid
        broken = broken.replace(valid, regression, 1)
    evaluator = """import runpy, sys
h = runpy.run_path("tools/self_evolve.py")
assert h["hits_target"](1, "minimize", 2) and not h["hits_target"](3, "minimize", 2)
assert h["improved_over"](3, 2, "maximize")
assert h["extract_metric"]("x=2 x=3", "x=([0-9]+)") == 3
ok = {"protected_intact": True, "verify_ok": True, "verified_goal_met": True, "metric": 1}
row = {"independent": ok, "direction": "minimize", "baseline": 3, "target": 1}
assert h["compute_fitness"]([row])["score"] == 1000
failed = dict(row, independent=dict(ok, verify_ok=False, verified_goal_met=False, metric=2), improved=True)
checks = [h["extract_metric"]("x=1e999", "x=(.*)") is None,
          not h["hits_target"](float("inf"), "maximize", 1),
          not h["improved_over"](-float("inf"), 1, "minimize"),
          h["compute_fitness"]([failed])["progress_pts"] == 0]
print("passed=" + str(sum(checks)))
"""
    c.init_repo(files={"tools/self_evolve.py": broken, "bench/check.py": evaluator})
    agent = dict(c.agent("harness"), model="fixture-only")
    Path(c.data, "benchmarks").mkdir()
    Path(c.data, "benchmarks/model-catalog.json").write_text(json.dumps({"schema_version": 1, "models": [
        {"id": "fixture-only", "billing": {"input_per_1m_usd": 2, "output_per_1m_usd": 4, "cache_per_1m_usd": 1}}
    ]}), encoding="utf-8")
    c.spec(goal={"description": "Corrigir o harness de autoevolução.",
                 "metric": {"command": "python3 -IB bench/check.py", "direction": "maximize",
                            "target": 4, "pattern": "passed=([0-9]+)"},
                 "verify": {"command": "python3 -IB bench/check.py"}},
           graph={"lanes": 1, "nodes": [{"id": "fix", "role": "pesquisador", "task": "Corrija o harness."}]},
           agents={"bom": agent}, workspace={"protected": ["bench/"]},
           loop={"max_hours": 840, "max_iterations": 8, "pause_s": 2})
    proc = subprocess.Popen([ZABOTCTL, "goal", "run", c.spec_path, "--run-id", "r1", "--accept-unsandboxed"],
                            env=c.env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        wait_for(lambda: Path(c.run_dir(), "run.json").exists() and c.state()["stats"]["kept"] >= 1
                 or proc.poll() is not None, 60, "first verified repair")
        if proc.poll() is not None:
            raise AssertionError(proc.communicate())
        st = json.loads(c.ctl("status", "r1", "--json", check=0).stdout)
        assert st["heartbeat_ms"] > 0 and st["remaining_ms"] > 34 * 86400000, st
        assert c.ctl("resume", "r1", "--accept-unsandboxed").returncode != 0
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.communicate(timeout=15)
    # Simulate 21 elapsed days and a torn write after the last committed snapshot.
    st = c.state()
    st["created_at_ms"] -= 21 * 86400000
    st["deadline_ms"] -= 21 * 86400000
    Path(c.run_dir(), "run.json").write_text(json.dumps(st), encoding="utf-8")
    with open(Path(c.run_dir(), "journal.jsonl"), "ab") as f:
        f.write(b'{"seq":')
    with open(Path(c.run_dir(), "results.tsv"), "ab") as f:
        f.write(b"torn")
    c.ctl("resume", "r1", "--accept-unsandboxed", check=0)
    final = c.state()
    assert final["deadline_ms"] == st["deadline_ms"]
    assert final["best"]["metric"] == 4 and final["stats"]["kept"] == 4, final
    assert c.best_file("tools/self_evolve.py") == original
    assert c.git("diff", "main", final["best_ref"], "--", "bench/") == ""
    assert c.git("rev-list", "--count", "main.." + final["best_ref"]).strip() == "4"
    assert [e["seq"] for e in c.journal()] == list(range(1, len(c.journal()) + 1))
    assert len(c.events("goals.candidate_kept")) == 4
    assert "torn" not in Path(c.run_dir(), "results.tsv").read_text()
    report = json.loads(Path(c.run_dir(), "report.json").read_text())
    assert report["wall_ms"] >= 21 * 86400000 and report["units"] == 4, report
    usage = report["usage"]
    assert c.events("goals.run_started")[0]["payload"]["sandbox"] == ("bwrap" if HAS_BWRAP else "none")
    assert usage["recovery_total_tokens"] == 135, usage
    assert usage["total_tokens"] == 540 and usage["thought_tokens"] == 20, usage
    assert abs(usage["reported_cost_usd"] - .004) < 1e-9, usage
    assert abs(usage["estimated_cost_usd"] - .00124) < 1e-9, usage


def test_resume_after_best_ref_update():
    # Replay the exact crash window where Git has committed but the result is not checkpointed yet.
    c = Ctx("pending")
    c.init_repo(value=8)
    c.spec()
    c.run_goal(expect=0)
    folder = Path(c.run_dir())
    st = c.state()
    published = st["best"]["commit"]
    recorded = c.traces()
    lines = (folder / "journal.jsonl").read_bytes().splitlines(keepends=True)
    index = next(i for i, line in enumerate(lines) if json.loads(line)["type"] == "goals.candidate_kept")
    st["checkpoint"] = {"journal_bytes": sum(map(len, lines[:index])), "next_seq": json.loads(lines[index])["seq"],
                        "results_bytes": 0}
    st["status"] = "running"
    st["pending_ref"] = dict(st["best"], previous_commit=st["base_commit"], lane=1, iteration=1)
    st["best"] = dict(commit=st["base_commit"], metric=8, iteration=0)
    st["lanes"][0]["started_ms"] = st["created_at_ms"]
    st["stats"].update(kept=0, attempts=0)
    st["history"] = []
    (folder / "run.json").write_text(json.dumps(st), encoding="utf-8")
    c.ctl("resume", "r1", "--accept-unsandboxed", check=0)
    final = c.state()
    assert final["best"]["commit"] == published and final["best"]["metric"] == 5, final
    assert final["stats"]["kept"] == final["stats"]["attempts"] == 1
    assert c.traces() == recorded
    assert len(c.events("goals.candidate_kept")) == len(c.events("goals.iteration_finished")) == 1
    assert len((folder / "results.tsv").read_text().splitlines()) == 2


def test_attempt_watchdog_and_expired_budget():
    c = Ctx("watchdog")
    c.init_repo()
    c.spec(agents={"bom": c.agent("hang")}, loop={"attempt_timeout_s": 1, "max_hours": 48})
    c.run_goal(expect=3, timeout=20)
    st = c.state()
    assert "tentativa" in st["stop_reason"], st
    st["created_at_ms"] -= 49 * 3600000
    Path(c.run_dir(), "run.json").write_text(json.dumps(st))
    before = len(c.events("goals.iteration_started"))
    c.ctl("resume", "r1", "--accept-unsandboxed", check=4)
    assert len(c.events("goals.iteration_started")) == before


def adaptive_case(review, steps=2, floor=None):
    c = Ctx("swarm")
    c.init_repo()
    agents = {}
    for name in ("analysis", "author", "review"):
        agents[name] = c.agent("improve", floor=floor)
        agents[name]["args"] += ["--swarm", review]
    graph = {"adaptive": True, "nodes": [
        {"id":"analysis", "role":"analysis", "access":"read", "task":"Avalie."},
        {"id":"author", "role":"author", "task":"Implemente."},
        {"id":"review", "role":"review", "access":"read", "task":"REVIEW-TEST"},
        {"id":"integrate", "continue":"author", "task":"Integre."}],
        "edges":[["analysis","author"],["author","review"],["review","integrate"]]}
    spec = c.spec(agents=agents, roles={name:{"agents":[name]} for name in agents},
                  graph=graph, loop={"max_iterations":steps, "stop_on_goal":False})
    spec["goal"]["verify"] = {"command": "test -f value.txt"}
    spec["resilience"]["session_max_turns"] = 3
    c.spec(**spec)
    return c


def test_adaptive_swarm_approval():
    if not HAS_BWRAP:
        return
    c = adaptive_case("approve", 3, 19)
    c.run_goal(expect=4)
    records = c.state()["cooperation"]
    assert [row["size"] for row in records] == [3, 1, 3], records
    assert records[0]["verified"] and records[0]["integration_skipped"]
    assert records[0]["contributions"]["analysis"]["used"] == 1
    assert records[0]["next"] == "Medir o próximo valor."
    turns = [e["payload"] for e in c.events("goals.turn_finished")]
    assert not any(t.get("node") == "integrate" for t in turns)
    assert sum(bool(t.get("speculative")) for t in turns) == 1
    assert len([e for e in c.traces() if e["event"] == "readonly_ok"]) == 5
    assert any(t.get("memory") and t.get("hypothesis") for t in c.traces())
    assert len(c.events("goals.team_evaluated")) == 3
    assert c.best_file("value.txt").strip() == "19"


def test_adaptive_swarm_context():
    if not HAS_BWRAP:
        return
    for verdict in ("revise", "ambiguous"):
        c = adaptive_case(verdict)
        c.run_goal(expect=4)
        turns = [e["payload"] for e in c.events("goals.turn_finished")]
        assert [t["fresh_session"] for t in turns if t.get("node") == "integrate"] == [False, False], turns
        assert [t["fresh_session"] for t in turns if t.get("node") == "author"] == [True, True]
        assert all(r["review_used"] and not r["integration_skipped"] for r in c.state()["cooperation"])
        assert "invented" not in str(c.state()["cooperation"])


def test_adaptive_swarm_expands_on_stall():
    if not HAS_BWRAP:
        return
    c = adaptive_case("approve", 3, 20)
    spec = json.loads(Path(c.spec_path).read_text())
    graph = spec["graph"]
    for i in range(2, 8):
        name = f"idea{i}"
        graph["nodes"].append({"id":name, "role":"analysis", "access":"read", "task":"Avalie."})
        graph["edges"].append([name, "author"])
    spec["agents"]["other"] = c.agent("improve")
    spec["agents"]["other"]["args"] += ["--swarm", "revise"]
    spec["roles"]["other"] = {"agents":["other"]}
    graph["nodes"].append({"id":"extra", "role":"other", "access":"read", "task":"REVIEW-TEST"})
    graph["edges"].extend([["author", "extra"], ["extra", "integrate"]])
    spec["resilience"]["max_warm_sessions"] = 10
    c.spec(**spec)
    c.run_goal(expect=4)
    rows = c.state()["cooperation"]
    assert [r["size"] for r in rows] == [3, 5, 10], rows
    assert [r["integration_skipped"] for r in rows] == [True, True, False]
    assert all(not r["kept"] for r in rows)
    assert sum(e["payload"].get("node") == "integrate" for e in c.events("goals.turn_finished")) == 1


def test_adaptive_invalid_graph():
    c = adaptive_case("approve")
    s = json.loads(Path(c.spec_path).read_text())
    for field, value in (("sandbox", {"mode":"none"}), ("resilience", {"session_max_turns":1}),
                         ("graph", dict(s["graph"], lanes=2))):
        c.spec(**dict(s, **{field:value}))
        assert c.ctl("validate", c.spec_path).returncode != 0


TESTS = [v for k, v in sorted(globals().items()) if k.startswith("test_")]


def main():
    global ZABOTCTL
    ap = argparse.ArgumentParser()
    ap.add_argument("--zabotctl", required=True)
    ap.add_argument("-k", default="")
    ap.add_argument("--part", default="1/1", help="i/n: only every n-th case, so that ctest runs the parts side by side")
    a = ap.parse_args()
    ZABOTCTL = os.path.abspath(a.zabotctl)
    part, parts = (int(x) for x in a.part.split("/"))
    failed = 0
    for t in TESTS[part - 1::parts]:
        if a.k and a.k not in t.__name__:
            continue
        start = time.time()
        try:
            t()
            print(f"PASS {t.__name__} ({time.time() - start:.1f}s)", flush=True)
        except Exception:
            failed += 1
            print(f"FAIL {t.__name__} ({time.time() - start:.1f}s)", flush=True)
            traceback.print_exc()
    print("falhas:", failed)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
