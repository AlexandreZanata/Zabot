#!/usr/bin/env python3
"""End-to-end tests for the dynamic graph orchestrator (`zabotctl run`), `zabotctl acp`,
and `zabotctl hub-bridge` (ADR-0015). Uses only temporary ZABOT_DATA_DIR (INV-15).
"""

import argparse
import json
import os
import subprocess
import sys
import tempfile
import traceback

HERE = os.path.dirname(os.path.abspath(__file__))
FAKE_ORCH = os.path.join(os.path.dirname(HERE), "fakes", "fake_orchestrator_agent.py")
ZABOTCTL = None


def check(cond, msg):
    if not cond:
        raise AssertionError(msg)


class OrchCtx:
    def __init__(self, name):
        self.tmp = tempfile.TemporaryDirectory(prefix=f"zabot-orch-{name}-")
        self.repo = os.path.join(self.tmp.name, "repo")
        self.data = os.path.join(self.tmp.name, "data")
        self.home = os.path.join(self.tmp.name, "home")
        self.trace = os.path.join(self.tmp.name, "trace.jsonl")
        os.makedirs(self.repo)
        os.makedirs(self.data)
        os.makedirs(self.home)
        self.env = dict(os.environ, ZABOT_DATA_DIR=self.data, HOME=self.home, LC_ALL="C.UTF-8")
        for k in ("GIT_DIR", "GIT_WORK_TREE", "XDG_DATA_HOME"):
            self.env.pop(k, None)
        self.git("init", "-q", "-b", "main")
        self.git("config", "user.name", "teste")
        self.git("config", "user.email", "teste@example.invalid")
        with open(os.path.join(self.repo, "shared.txt"), "w", encoding="utf-8") as f:
            f.write("base\n")
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "base")

    def git(self, *args):
        return subprocess.run(["git", *args], cwd=self.repo, env=self.env, check=True,
                              capture_output=True, text=True).stdout.strip()

    def write_cfg(self, transport="acp", break_first=False, conflict=False, verify_cmd=""):
        orch_args = ["-I", FAKE_ORCH, "--role", "orchestrator", "--transport", transport, "--trace", self.trace]
        if conflict:
            orch_args.append("--conflict")
        worker_args = ["-I", FAKE_ORCH, "--role", "worker", "--trace", self.trace]
        if break_first:
            worker_args.append("--break-first")
        rev_args = ["-I", FAKE_ORCH, "--role", "reviewer", "--trace", self.trace]
        cfg = {
            "name": f"orch-{transport}",
            "project": self.repo,
            "goal": "Criar alpha.txt e beta.txt em paralelo e revisar.",
            "agents": {
                "orch": {"agent": "claude-code", "command": sys.executable, "args": orch_args},
                "worker-a": {"agent": "opencode", "command": sys.executable, "args": worker_args},
                "reviewer-b": {"agent": "codex", "command": sys.executable, "args": rev_args},
            },
            "roles": {
                "orchestrator": {"agents": ["orch"], "assign": "failover"},
                "implement": {"agents": ["worker-a"], "assign": "rotate"},
                "review": {"agents": ["reviewer-b", "worker-a"], "assign": "failover"},
            },
            "limits": {"max_concurrent": 3, "max_tasks": 16, "turn_timeout_s": 60, "max_orchestrator_turns": 4},
            "auto_integrate": True,
            # Fake script and trace live outside the sandbox's empty tmpfs /home and /tmp.
            "sandbox": {
                "readable": [os.path.dirname(FAKE_ORCH), os.path.dirname(ZABOTCTL)]
                + ([d for d in ["/tmp/opencode/Qt/6.8.3/gcc_64"] if os.path.isdir(d)]),
                "writable": [self.tmp.name],
            },
        }
        if verify_cmd:
            cfg["verify"] = {"command": verify_cmd, "retries": 2, "timeout_s": 30}
        p = os.path.join(self.tmp.name, "orchestrator.json")
        with open(p, "w", encoding="utf-8") as f:
            json.dump(cfg, f, indent=2)
        return p


def run_transport_test(transport):
    c = OrchCtx(f"tr-{transport}")
    cfg = c.write_cfg(transport=transport, break_first=(transport == "acp"),
                      verify_cmd="! grep -q BROKEN alpha.txt beta.txt 2>/dev/null || exit 1" if transport == "acp" else "")
    r = subprocess.run([ZABOTCTL, "run", "start", cfg, "--run-id", f"run-{transport}"],
                       env=c.env, capture_output=True, text=True, timeout=120)
    check(r.returncode == 0, f"transport={transport} failed rc={r.returncode}\nSTDOUT:{r.stdout}\nSTDERR:{r.stderr}")
    ref = f"refs/zabot/run/run-{transport}/head"
    files = c.git("ls-tree", "--name-only", ref).splitlines()
    check("alpha.txt" in files and "beta.txt" in files, f"{transport}: expected alpha.txt and beta.txt in {files}")
    if transport == "acp":
        check("BROKEN" not in c.git("show", f"{ref}:alpha.txt"), "verify fix loop did not repair alpha.txt")
    # No local branch and no folder stays behind (ADR-0023).
    check(c.git("branch", "--format=%(refname:short)") == "main", "a local branch was created")
    check(len(c.git("worktree", "list").splitlines()) == 1, c.git("worktree", "list"))
    # Main checkout must remain untouched (INV-07).
    check(not os.path.exists(os.path.join(c.repo, "alpha.txt")), "main checkout was modified!")
    # Check status JSON and journal events.
    st = subprocess.run([ZABOTCTL, "run", "status", f"run-{transport}", "--json"],
                        env=c.env, capture_output=True, text=True, check=True)
    data = json.loads(st.stdout)
    check(data["status"] == "completed", f"unexpected status: {data['status']}")
    check(len(data["graph"]["tasks"]) == 3, f"expected 3 tasks (deduped), got {len(data['graph']['tasks'])}")
    check(data["board"]["plan"]["version"] == 1, "board write missing")
    check(len(data["artifacts"]) == 1, "artifact missing")
    review_task = [t for t in data["graph"]["tasks"] if t["role"] == "review"][0]
    check(review_task["agent"] == "codex", f"expected cross-vendor reviewer codex, got {review_task['agent']}")


def test_transport_acp_and_verify_fix():
    run_transport_test("acp")


def test_transport_http():
    run_transport_test("http")


def test_transport_stdio_bridge():
    run_transport_test("stdio")


def test_merge_conflict_reported():
    c = OrchCtx("conflict")
    cfg = c.write_cfg(transport="http", conflict=True)
    r = subprocess.run([ZABOTCTL, "run", "start", cfg, "--run-id", "run-conflict"],
                       env=c.env, capture_output=True, text=True, timeout=120)
    check(r.returncode == 0, f"conflict run failed: {r.stderr}")
    st = json.loads(subprocess.run([ZABOTCTL, "run", "status", "run-conflict", "--json"],
                                   env=c.env, capture_output=True, text=True, check=True).stdout)
    statuses = sorted(t["status"] for t in st["graph"]["tasks"])
    check(statuses == ["completed", "failed"], f"expected one completed and one conflict-failed, got {statuses}")
    # Cleaning keeps the result and the work that did not get in; --all removes both.
    result = st["target_ref"]
    lost = [t["branch"] for t in st["graph"]["tasks"] if t["status"] == "failed"][0]
    clean = [ZABOTCTL, "run", "clean", "run-conflict"]
    r = subprocess.run(clean, env=c.env, capture_output=True, text=True)
    refs = c.git("for-each-ref", "--format=%(refname)", "refs/zabot").split()
    check(r.returncode == 0 and result in refs and lost in refs and lost in r.stdout, f"clean: {r.stdout} {r.stderr} {refs}")
    r = subprocess.run(clean + ["--all"], env=c.env, capture_output=True, text=True)
    refs = c.git("for-each-ref", "--format=%(refname)", "refs/zabot").split()
    check(r.returncode == 0 and not [x for x in refs if "/rescue/" not in x], f"clean --all: {r.stdout} {r.stderr} {refs}")


def test_acp_facade_end_to_end():
    c = OrchCtx("acp-facade")
    cfg = c.write_cfg(transport="acp")
    p = subprocess.Popen([ZABOTCTL, "acp", "--config", cfg], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE, text=True, env=c.env)
    msgs = []

    def send(obj):
        p.stdin.write(json.dumps(obj) + "\n")
        p.stdin.flush()

    def recv_until(want_id):
        while True:
            line = p.stdout.readline()
            if not line:
                raise AssertionError(f"unexpected EOF from zabotctl acp; stderr={p.stderr.read()}")
            m = json.loads(line)
            msgs.append(m)
            if m.get("id") == want_id:
                return m

    send({"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": 1}})
    init = recv_until(1)
    check(init["result"]["agentInfo"]["name"] == "zabot-orchestrator", f"bad agentInfo: {init}")

    send({"jsonrpc": "2.0", "id": 2, "method": "session/new", "params": {"cwd": c.repo}})
    sess = recv_until(2)
    sid = sess["result"]["sessionId"]

    send({"jsonrpc": "2.0", "id": 3, "method": "session/prompt",
          "params": {"sessionId": sid, "prompt": [{"type": "text", "text": "Criar alpha e beta"}]}})
    pr = recv_until(3)
    p.stdin.close()
    p.wait(timeout=10)
    check(pr["result"]["stopReason"] == "end_turn", f"bad stopReason: {pr}")
    updates = [m["params"]["update"]["sessionUpdate"] for m in msgs if m.get("method") == "session/update"]
    check("plan" in updates, f"missing plan update in {updates}")
    check("agent_message_chunk" in updates, f"missing agent_message_chunk in {updates}")


def test_task_wait_timeout_contract():
    schema_path = os.path.abspath(os.path.join(HERE, "..", "..", "docs", "protocol", "schemas", "hub-tools.schema.json"))
    with open(schema_path, encoding="utf-8") as f:
        schema = json.load(f)
    check(schema["$defs"]["task_wait"]["properties"]["timeout_s"]["maximum"] == 300, schema["$defs"]["task_wait"])
    roles = schema["$defs"]["task_create"]["properties"]["role"]["enum"]
    for role in ("implement", "review", "test", "research", "integrate", "algorithm", "heavy", "repair"):
        check(role in roles, f"task_create role enum missing {role!r}: {roles}")
    avail = schema["$defs"]["agents_available"]["properties"]["role"]["enum"]
    for role in ("implement", "review", "test", "research", "integrate", "algorithm", "heavy", "repair"):
        check(role in avail, f"agents_available role enum missing {role!r}: {avail}")
    result_outputs = schema["x-outputs"]["task_result"]
    check("diff" in result_outputs and "diff_ref" not in result_outputs,
          f"task_result outputs must expose diff instead of diff_ref: {result_outputs}")
    create_outputs = schema["x-outputs"]["task_create"]
    check("deduplicated" in create_outputs,
          f"task_create outputs must document deduplicated: {create_outputs}")
    status_outputs = schema["x-outputs"]["task_status"]
    for field in ("tasks[].wave", "tasks[].metric", "tasks[].metric_outcome"):
        check(field in status_outputs, f"task_status outputs missing {field}: {status_outputs}")


TESTS = [
    test_transport_acp_and_verify_fix,
    test_transport_http,
    test_transport_stdio_bridge,
    test_merge_conflict_reported,
    test_acp_facade_end_to_end,
    test_task_wait_timeout_contract,
]


def main():
    global ZABOTCTL
    ap = argparse.ArgumentParser()
    ap.add_argument("--zabotctl", required=True)
    ap.add_argument("-k", default="")
    args = ap.parse_args()
    ZABOTCTL = os.path.abspath(args.zabotctl)
    failed = 0
    for fn in TESTS:
        if args.k and args.k not in fn.__name__:
            continue
        try:
            fn()
            print(f"PASS {fn.__name__}")
        except Exception:  # noqa: BLE001
            failed += 1
            print(f"FAIL {fn.__name__}")
            traceback.print_exc()
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
