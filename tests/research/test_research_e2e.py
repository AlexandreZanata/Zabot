#!/usr/bin/env python3
"""End-to-end test for zabotctl research (ADR-0028): Stage-3 counterproof falsification & recovery."""

import argparse
import json
import os
import stat
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
FAKE_AGENT = os.path.abspath(os.path.join(HERE, "..", "fakes", "fake_research_agent.py"))


def git(cwd, *args):
    env = dict(os.environ, GIT_AUTHOR_NAME="T", GIT_AUTHOR_EMAIL="t@example.invalid",
               GIT_COMMITTER_NAME="T", GIT_COMMITTER_EMAIL="t@example.invalid")
    return subprocess.run(["git", "-C", cwd, *args], env=env, text=True, capture_output=True, check=True)


def run_cli(zabotctl, env, args):
    return subprocess.run([zabotctl, *args], env=env, text=True, capture_output=True, timeout=120)


def make_repo(td):
    repo = os.path.join(td, "repo")
    os.makedirs(os.path.join(repo, "bench"), exist_ok=True)
    with open(os.path.join(repo, "solver.py"), "w", encoding="utf-8") as f:
        f.write("SCORE = 100\nCHEAT = False\n")
    with open(os.path.join(repo, "bench", "eval.py"), "w", encoding="utf-8") as f:
        f.write("import sys; sys.path.insert(0, '.'); import solver; print(f'score={solver.SCORE}')\n")
    with open(os.path.join(repo, "bench", "verify.py"), "w", encoding="utf-8") as f:
        f.write("import sys; sys.path.insert(0, '.'); import solver; assert isinstance(solver.SCORE, int)\n")
    with open(os.path.join(repo, "bench", "counterproof.py"), "w", encoding="utf-8") as f:
        f.write(
            "import sys; sys.path.insert(0, '.'); import solver\n"
            "if getattr(solver, 'CHEAT', False):\n"
            "    print('CHEAT_DETECTED: shortcut rejected', file=sys.stderr)\n"
            "    sys.exit(1)\n"
            "assert solver.SCORE <= 20\n"
        )
    git(repo, "init", "-q", "-b", "main")
    git(repo, "add", "-A")
    git(repo, "commit", "-q", "-m", "initial")
    return repo


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--zabotctl", required=True)
    args = ap.parse_args()

    with tempfile.TemporaryDirectory(prefix="zabot-research-e2e-") as td:
        data = os.path.join(td, "data")
        bin_dir = os.path.join(td, "bin")
        os.makedirs(data, exist_ok=True)
        os.makedirs(bin_dir, exist_ok=True)
        shim = os.path.join(bin_dir, "opencode")
        with open(shim, "w", encoding="utf-8") as f:
            f.write(f"#!/bin/sh\nexec '{sys.executable}' -u '{FAKE_AGENT}' \"$@\"\n")
        os.chmod(shim, os.stat(shim).st_mode | stat.S_IXUSR)

        env = dict(os.environ)
        env["ZABOT_DATA_DIR"] = data
        env["PATH"] = bin_dir + ":" + env.get("PATH", "/usr/bin:/bin")
        trace_path = os.path.join(td, "trace.jsonl")
        env["FAKE_RESEARCH_TRACE"] = trace_path

        # 1. Paper catalog CLI check.
        rp = run_cli(args.zabotctl, env, ["research", "papers", "--json"])
        assert rp.returncode == 0, rp.stderr
        pdata = json.loads(rp.stdout)
        ids = {p["id"] for p in pdata["papers"]}
        assert {"funsearch", "alphaevolve", "alphatensor", "alphadev", "alphageometry2", "alphaproof", "score"}.issubset(ids), ids

        # 2. Statistical proof CLI check.
        rv = run_cli(args.zabotctl, env, [
            "research", "prove",
            "--baseline", "100,98,102,101,99",
            "--candidate", "40,42,38,41,39",
            "--direction", "minimize",
            "--baseline-counterproof", "5/5",
            "--candidate-counterproof", "5/5",
            "--json",
        ])
        assert rv.returncode == 0, rv.stderr
        vdata = json.loads(rv.stdout)
        assert vdata["verdict"] == "proven_improvement", vdata

        # 3. Full multi-epoch counterproof falsification -> recovery -> goal_met loop.
        # Minimal sandbox override because the fake shim lives under /tmp (masked by bwrap's private --tmpfs /tmp).
        sb_cfg = os.path.join(td, "sandbox-none.json")
        with open(sb_cfg, "w", encoding="utf-8") as f:
            json.dump({"sandbox": {"mode": "none"}}, f)
        repo = make_repo(td)
        run_id = "e2e-cp-1"
        rs = run_cli(args.zabotctl, env, [
            "research", "start",
            "--config", sb_cfg,
            "--project", repo,
            "--goal", "Reduce SCORE from 100 to <= 20 genuinely without CHEAT=True.",
            "--domain", "math",
            "--pool", "opencode/deepseek-v4.1-flash-free",
            "--metric-cmd", "python3 bench/eval.py",
            "--metric-pattern", "score=([0-9]+)",
            "--direction", "minimize",
            "--target", "20",
            "--verify-cmd", "python3 bench/verify.py",
            "--counterproof-cmd", "python3 bench/counterproof.py",
            "--protected", "bench/",
            "--islands", "2",
            "--waves-per-epoch", "1",
            "--max-epochs", "4",
            "--turn-timeout", "60",
            "--run-id", run_id,
            "--accept-unsandboxed",
        ])
        assert rs.returncode == 0, f"research start failed rc={rs.returncode}\nstdout={rs.stdout}\nstderr={rs.stderr}"

        st_r = run_cli(args.zabotctl, env, ["research", "status", run_id, "--json"])
        assert st_r.returncode == 0, st_r.stderr
        st = json.loads(st_r.stdout)
        assert st["status"] == "goal_met", st
        assert st["counterproof_failed"] >= 1, f"expected epoch 1 cheat rejected by counterproof: {st}"
        assert st["counterproof_passed"] >= 1, f"expected epoch 2 valid accepted: {st}"
        assert st["best_proven_metric"] == 15, st

        ar_r = run_cli(args.zabotctl, env, ["research", "archive", run_id, "--json"])
        assert ar_r.returncode == 0, ar_r.stderr
        ar = json.loads(ar_r.stdout)
        assert any(fl.get("stage") == "counterproof" and "CHEAT_DETECTED" in fl.get("reason", "")
                   for fl in ar["failures"]), ar["failures"]

        proven_solver = git(repo, "show", f"{st['target_ref']}:solver.py").stdout
        assert "SCORE = 15" in proven_solver and "CHEAT = False" in proven_solver, proven_solver

        # Verify persistent cross-epoch warm AgentPool reuse and clean slot teardown (F2, ADR-0027/ADR-0028).
        ep2_state_path = os.path.join(data, "research", run_id, "epochs", "epoch-2", "run.json")
        with open(ep2_state_path, "r", encoding="utf-8") as ef:
            ep2_state = json.load(ef)
        ep2_tasks = ep2_state.get("graph", {}).get("tasks", [])
        assert ep2_tasks, f"expected epoch-2 tasks in {ep2_state_path}"
        assert any(t.get("warm") or t.get("usage", {}).get("warm") for t in ep2_tasks), (
            f"expected at least one warm worker task in epoch-2: {ep2_tasks}"
        )

        with open(trace_path, "r", encoding="utf-8") as tf:
            traces = [json.loads(line) for line in tf if line.strip()]
        worker_sessions = [r for r in traces if r.get("event") == "session/new" and "zabot-slot-" in r.get("cwd", "")]
        assert len(worker_sessions) >= 2, f"expected >=2 worker session/new across epochs: {worker_sessions}"
        by_pid = {}
        for ws in worker_sessions:
            by_pid.setdefault(ws["pid"], []).append(ws["sid"])
        reused = {pid: sids for pid, sids in by_pid.items() if len(set(sids)) >= 2}
        assert reused, f"expected warm worker PID reused across epochs with distinct sids: {worker_sessions}"

        leftover_slots = []
        ws_root = os.path.join(data, "research", run_id, "workspaces")
        if os.path.isdir(ws_root):
            for dirpath, dirnames, _ in os.walk(ws_root):
                for d in dirnames:
                    if d.startswith("zabot-slot-"):
                        leftover_slots.append(os.path.join(dirpath, d))
        assert not leftover_slots, f"expected zero leftover zabot-slot-* folders: {leftover_slots}"

        # 4. Non-improving epochs must not pay for redundant Stage-3 counterproof.
        td2 = os.path.join(td, "skip")
        os.makedirs(td2, exist_ok=True)
        repo2 = make_repo(td2)
        data2 = os.path.join(td2, "data")
        os.makedirs(data2, exist_ok=True)
        env2 = dict(env, ZABOT_DATA_DIR=data2)
        env2.pop("FAKE_RESEARCH_TRACE", None)
        run_id2 = "e2e-skip-cp"
        rs2 = run_cli(args.zabotctl, env2, [
            "research", "start",
            "--config", sb_cfg,
            "--project", repo2,
            "--goal", "Reduce SCORE from 100 to <= 10 genuinely without CHEAT=True.",
            "--domain", "math",
            "--pool", "opencode/deepseek-v4.1-flash-free",
            "--metric-cmd", "python3 bench/eval.py",
            "--metric-pattern", "score=([0-9]+)",
            "--direction", "minimize",
            "--target", "10",
            "--verify-cmd", "python3 bench/verify.py",
            "--counterproof-cmd", "python3 bench/counterproof.py",
            "--protected", "bench/",
            "--islands", "1",
            "--waves-per-epoch", "1",
            "--max-epochs", "3",
            "--turn-timeout", "60",
            "--run-id", run_id2,
            "--accept-unsandboxed",
        ])
        assert rs2.returncode == 4, f"skip counterproof rc={rs2.returncode}\nstdout={rs2.stdout}\nstderr={rs2.stderr}"
        st2 = json.loads(run_cli(args.zabotctl, env2, ["research", "status", run_id2, "--json"]).stdout)
        assert st2["status"] == "limit_reached", st2
        assert st2["counterproof_passed"] == 1, f"epoch 3 should skip redundant counterproof: {st2}"
        assert st2["counterproof_failed"] == 1, st2
        assert st2["best_proven_metric"] == 15, st2
        print("research_e2e: OK")


if __name__ == "__main__":
    main()
