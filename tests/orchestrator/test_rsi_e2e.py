#!/usr/bin/env python3
"""End-to-end tests for ADR-0027 dynamic RSI loop and declarative model pool."""

import argparse
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tempfile
import time

FAKE_AGENT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "fakes", "fake_rsi_agent.py"))


def git(cwd, *args):
    return subprocess.run(["git", "-C", cwd, *args], check=True, capture_output=True, text=True)


def make_repo(root):
    repo = os.path.join(root, "repo")
    os.makedirs(os.path.join(repo, "bench"), exist_ok=True)
    with open(os.path.join(repo, "solver.py"), "w", encoding="utf-8") as f:
        f.write("SCORE = 100\n")
    with open(os.path.join(repo, "bench", "evaluate.py"), "w", encoding="utf-8") as f:
        f.write(
            "import re\n"
            "txt = open('solver.py', encoding='utf-8').read()\n"
            "m = re.search(r'SCORE\\s*=\\s*(\\d+)', txt)\n"
            "print(f'score={m.group(1) if m else 999}')\n"
        )
    git(repo, "init", "-q", "-b", "main")
    git(repo, "config", "user.name", "rsi-test")
    git(repo, "config", "user.email", "rsi-test@example.invalid")
    git(repo, "add", "-A")
    git(repo, "commit", "-q", "-m", "baseline")
    base = git(repo, "rev-parse", "HEAD").stdout.strip()
    return repo, base


def base_config(repo, scenario, selection="best_candidate", max_waves=5, trace=None):
    worker_args = ["-u", FAKE_AGENT, "--role", "worker", "--scenario", scenario, "--label", "w1"]
    if trace:
        worker_args += ["--trace", trace]
    return {
        "name": f"rsi-{scenario}",
        "project": repo,
        "goal": f"Minimize score in solver.py to <= 50 ({scenario}).",
        "agents": {
            "orch": {
                "agent": "opencode",
                "command": sys.executable,
                "args": ["-u", FAKE_AGENT, "--role", "orchestrator", "--scenario", scenario, "--label", "orch"],
                "max_concurrent": 1,
            },
            "worker1": {
                "agent": "opencode",
                "command": sys.executable,
                "args": worker_args,
                "max_concurrent": 1,
            },
        },
        "roles": {
            "orchestrator": {"agents": ["orch"], "assign": "failover"},
            "implement": {"agents": ["worker1"], "assign": "rotate"},
        },
        "metric": {
            "command": "python3 bench/evaluate.py",
            "pattern": "score=([0-9]+)",
            "direction": "minimize",
            "target": 50,
            "timeout_s": 30,
        },
        "rsi": {
            "enabled": True,
            "selection_mode": selection,
            "max_waves": max_waves,
            "protected_paths": ["bench/"],
            "stall_threshold": 2,
            "stop_on_goal": True,
        },
        "limits": {
            "max_concurrent": 2,
            "turn_timeout_s": 60,
        },
        "sandbox": {"mode": "none"},
    }


def run_zabotctl(zabotctl, data_dir, args, extra_env=None):
    env = dict(os.environ)
    env["ZABOT_DATA_DIR"] = data_dir
    if extra_env:
        env.update(extra_env)
    return subprocess.run([zabotctl, *args, "--accept-unsandboxed"],
                          env=env, capture_output=True, text=True, timeout=120)


def load_run_state(data_dir, run_id):
    p = os.path.join(data_dir, "runs", run_id, "run.json")
    with open(p, encoding="utf-8") as f:
        return json.load(f)


def load_journal_types(data_dir, run_id):
    p = os.path.join(data_dir, "runs", run_id, "journal.jsonl")
    types = []
    with open(p, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line:
                types.append(json.loads(line).get("type"))
    return types


def assert_eq(got, exp, msg):
    if got != exp:
        raise AssertionError(f"{msg}: expected {exp!r}, got {got!r}")


def test_resume_wave(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, _ = make_repo(td)
        data = os.path.join(td, "data")
        folder = Path(data, "runs", "durable")
        cfg = base_config(repo, "hill_climb")
        cfg["limits"].update(max_hours=1008, wave_timeout_s=120)
        cfg["rsi"]["pause_s"] = 15
        cfg_file = Path(td, "cfg.json")
        cfg_file.write_text(json.dumps(cfg))
        env = dict(os.environ, ZABOT_DATA_DIR=data)
        launch = [zabotctl, "rsi", "start", str(cfg_file), "--run-id", "durable", "--accept-unsandboxed"]
        with subprocess.Popen(launch, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) as proc:
            try:
                end = time.monotonic() + 60
                while time.monotonic() < end:
                    if proc.poll() is not None:
                        raise AssertionError(proc.communicate())
                    if (folder / "run.json").exists() and load_run_state(data, "durable").get("rsi_wave") == 1:
                        break
                    time.sleep(.05)
                else:
                    raise AssertionError("no wave checkpoint")
                status = json.loads(subprocess.check_output([zabotctl, "rsi", "status", "durable", "--json"], env=env))
                assert status["remaining_ms"] > 41 * 86400000 and status["heartbeat_ms"] > 0, status
                before = (folder / "config.json").read_bytes()
                cfg["goal"] = "Must not overwrite the active config"
                cfg_file.write_text(json.dumps(cfg))
                assert subprocess.run(launch, env=env, capture_output=True, timeout=10).returncode != 0
                assert before == (folder / "config.json").read_bytes()
                subprocess.run([zabotctl, "rsi", "pause", "durable"], env=env, check=True, timeout=10)
                assert proc.wait(timeout=30) == 3
            finally:
                if proc.poll() is None:
                    proc.kill()
        with (folder / "journal.jsonl").open("ab") as f:
            f.write(b'{"seq":')
        rv = run_zabotctl(zabotctl, data, ["rsi", "resume", "durable"])
        assert rv.returncode == 0, (rv.stdout, rv.stderr)
        st = load_run_state(data, "durable")
        assert st["best_metric"] == 40 and st["rsi_kept"] == 2 and st["boot_epoch"] == 2, st
        assert st["deadline_ms"] == status["deadline_ms"]
        assert st["usage"]["total_tokens"] >= 24
        assert st["usage"]["total_tokens"] == 12 * st["usage"]["turns"]
        assert json.loads((folder / "report.json").read_text())["usage"] == st["usage"]
        assert load_journal_types(data, "durable").count("orchestration.rsi_baseline_measured") == 1
        assert not (folder / "integration").exists()


def test_hill_climb(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, _ = make_repo(td)
        data = os.path.join(td, "data")
        trace = os.path.join(td, "hill_trace.jsonl")
        cfg_path = os.path.join(td, "cfg.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump(base_config(repo, "hill_climb", trace=trace), f)
        r = run_zabotctl(zabotctl, data, ["rsi", "start", cfg_path, "--run-id", "hill-1"])
        assert_eq(r.returncode, 0, f"hill_climb rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, "hill-1")
        assert_eq(st["status"], "goal_met", "hill_climb status")
        assert_eq(st["baseline_metric"], 100, "hill_climb baseline")
        assert_eq(st["best_metric"], 40, "hill_climb best_metric")
        assert_eq(st["rsi_kept"], 2, "hill_climb kept")
        assert_eq(st["rsi_wave"], 2, "hill_climb wave count")
        # Wave 2 worker must reuse the warm ACP process via fresh session/new (ADR-0027 Perf #1).
        tasks = st["graph"]["tasks"]
        wave2 = [t for t in tasks if t.get("wave") == 2]
        assert wave2 and wave2[0].get("usage", {}).get("warm") is True, f"expected wave 2 warm reuse, got {wave2}"
        sess_events = []
        with open(trace, encoding="utf-8") as f:
            for line in f:
                ev = json.loads(line)
                if ev.get("event") == "session/new":
                    sess_events.append(ev)
        assert len(sess_events) >= 2, f"expected >=2 session/new events, got {sess_events}"
        assert sess_events[0]["pid"] == sess_events[1]["pid"], f"expected same worker PID across waves: {sess_events}"
        assert sess_events[0]["sid"] != sess_events[1]["sid"], f"expected fresh sessionId per task: {sess_events}"
        tsv = open(os.path.join(data, "runs", "hill-1", "results.tsv"), encoding="utf-8").read()
        assert "baseline" in tsv and "kept" in tsv, tsv
        head_solver = git(repo, "show", f"{st['target_ref']}:solver.py").stdout
        assert "SCORE = 40" in head_solver, head_solver


def test_regression_rejection(zabotctl, selection):
    with tempfile.TemporaryDirectory() as td:
        repo, _ = make_repo(td)
        data = os.path.join(td, "data")
        cfg_path = os.path.join(td, "cfg.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump(base_config(repo, "regression", selection=selection, max_waves=5), f)
        rid = f"reg-{selection}"
        r = run_zabotctl(zabotctl, data, ["rsi", "start", cfg_path, "--run-id", rid])
        assert_eq(r.returncode, 0, f"regression {selection} rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, rid)
        assert_eq(st["status"], "goal_met", f"regression {selection} status")
        assert_eq(st["best_metric"], 45, f"regression {selection} best_metric")
        assert st["rsi_discarded"] >= 1, f"expected discarded wave/candidate in {selection}: {st}"
        events = load_journal_types(data, rid)
        if selection == "wave_integrate":
            assert "orchestration.rsi_wave_reverted" in events, events
        head_solver = git(repo, "show", f"{st['target_ref']}:solver.py").stdout
        assert "SCORE = 45" in head_solver, head_solver


def test_tamper_protection(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, base = make_repo(td)
        data = os.path.join(td, "data")
        cfg_path = os.path.join(td, "cfg.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump(base_config(repo, "tamper", max_waves=4), f)
        r = run_zabotctl(zabotctl, data, ["rsi", "start", cfg_path, "--run-id", "tamper-1"])
        assert_eq(r.returncode, 0, f"tamper rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, "tamper-1")
        assert_eq(st["status"], "goal_met", "tamper status")
        assert_eq(st["best_metric"], 45, "tamper best_metric")
        events = load_journal_types(data, "tamper-1")
        assert "orchestration.protected_reverted" in events, events
        diff_bench = git(repo, "diff", f"{base}..{st['target_ref']}", "--", "bench/").stdout
        assert_eq(diff_bench.strip(), "", "bench/ must remain untouched")


def test_parallel_competing_pool(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, _ = make_repo(td)
        data = os.path.join(td, "data")
        trace = os.path.join(td, "trace.jsonl")
        cfg = base_config(repo, "parallel", max_waves=3, trace=trace)
        cfg["agents"]["worker2"] = {
            "agent": "opencode",
            "command": sys.executable,
            "args": ["-u", FAKE_AGENT, "--role", "worker", "--scenario", "parallel", "--label", "w2", "--trace", trace],
            "max_concurrent": 1,
        }
        cfg["roles"]["implement"] = {"agents": ["worker1", "worker2"], "assign": "auto"}
        cfg["auto"] = {"enabled": True, "profile": "value", "spread_busy_load": True, "consider_effort": False}
        cfg_path = os.path.join(td, "cfg.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump(cfg, f)
        r = run_zabotctl(zabotctl, data, ["rsi", "start", cfg_path, "--run-id", "par-1"])
        assert_eq(r.returncode, 0, f"parallel rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, "par-1")
        assert_eq(st["status"], "goal_met", "parallel status")
        assert_eq(st["best_metric"], 45, "parallel best_metric")
        labels = set()
        with open(trace, encoding="utf-8") as f:
            for line in f:
                if line.strip():
                    ev = json.loads(line)
                    if "event" not in ev and "label" in ev:
                        labels.add(ev["label"])
        assert labels == {"w1", "w2"}, f"expected both pool models used, got {labels}"


def test_max_waves_limit(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, base = make_repo(td)
        data = os.path.join(td, "data")
        cfg_path = os.path.join(td, "cfg.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump(base_config(repo, "limit", max_waves=2), f)
        r = run_zabotctl(zabotctl, data, ["rsi", "start", cfg_path, "--run-id", "limit-1"])
        assert_eq(r.returncode, 4, f"max_waves rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, "limit-1")
        assert_eq(st["status"], "limit_reached", "limit status")
        assert_eq(st["best_rev"], base, "best_rev stays at baseline")
        assert_eq(st["rsi_wave"], 2, "rsi_wave count")


def test_zero_json_cli_pool(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, _ = make_repo(td)
        data = os.path.join(td, "data")
        fake_bin = os.path.join(td, "bin")
        os.makedirs(fake_bin, exist_ok=True)
        # Shim `opencode` on PATH so --pool opencode-go/deepseek-v4.1-flash resolves via AgentLaunch offline.
        shim = os.path.join(fake_bin, "opencode")
        role_marker = os.path.join(td, "role_seen.txt")
        with open(shim, "w", encoding="utf-8") as f:
            f.write(
                f"#!/usr/bin/env python3\n"
                f"import os, sys\n"
                f"role = 'orchestrator' if not os.path.exists({role_marker!r}) else 'worker'\n"
                f"if role == 'orchestrator':\n"
                f"    open({role_marker!r}, 'w').write('1')\n"
                f"os.execv({sys.executable!r}, [{sys.executable!r}, '-u', {FAKE_AGENT!r}, '--role', role, '--scenario', 'hill_climb', '--label', 'shim'])\n"
            )
        os.chmod(shim, os.stat(shim).st_mode | stat.S_IXUSR)
        extra_env = {"PATH": fake_bin + os.pathsep + os.environ.get("PATH", "")}

        # Verify pure zero-JSON CLI validation rejects missing metric before launching.
        bad = run_zabotctl(zabotctl, data, [
            "rsi", "start",
            "--project", repo,
            "--goal", "missing metric test",
            "--pool", "opencode-go/deepseek-v4.1-flash",
            "--run-id", "cli-bad",
        ], extra_env=extra_env)
        assert bad.returncode != 0, "expected validation error without metric"

        # Minimal sandbox override because the fake shim lives under /tmp (masked by bwrap's private --tmpfs /tmp).
        sb_cfg = os.path.join(td, "sandbox-none.json")
        with open(sb_cfg, "w", encoding="utf-8") as f:
            json.dump({"sandbox": {"mode": "none"}}, f)
        r = run_zabotctl(zabotctl, data, [
            "rsi", "start", sb_cfg,
            "--project", repo,
            "--goal", "Minimize score to <= 50",
            "--pool", "opencode-go/deepseek-v4.1-flash",
            "--metric-cmd", "python3 bench/evaluate.py",
            "--metric-pattern", "score=([0-9]+)",
            "--direction", "minimize",
            "--target", "50",
            "--protected", "bench/",
            "--max-waves", "4",
            "--max-concurrent", "1",
            "--run-id", "cli-1",
        ], extra_env=extra_env)
        assert_eq(r.returncode, 0, f"zero-json cli rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, "cli-1")
        assert_eq(st["status"], "goal_met", "zero-json cli status")
        assert_eq(st["best_metric"], 40, "zero-json cli best_metric")
        assert os.path.exists(os.path.join(data, "runs", "cli-1", "config.json")), "persisted config.json missing"


def test_head1_repair_collapses_commit(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, base = make_repo(td)
        with open(os.path.join(repo, "bench", "verify_step.sh"), "w", encoding="utf-8") as f:
            f.write(
                "#!/bin/sh\n"
                "cur=$(sed -n 's/SCORE = \\([0-9]*\\)/\\1/p' solver.py)\n"
                "prev=$(git show HEAD~1:solver.py | sed -n 's/SCORE = \\([0-9]*\\)/\\1/p')\n"
                "[ $((prev - cur)) -ge 1 ] && [ $((prev - cur)) -le 3 ]\n"
            )
        git(repo, "add", "-A")
        git(repo, "commit", "-q", "-m", "add verify_step")
        data = os.path.join(td, "data")
        cfg = base_config(repo, "head1_repair", max_waves=3)
        cfg["metric"]["target"] = 97
        cfg["verify"] = {"command": "sh bench/verify_step.sh", "timeout_s": 30, "retries": 2}
        cfg_path = os.path.join(td, "cfg.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump(cfg, f)
        r = run_zabotctl(zabotctl, data, ["rsi", "start", cfg_path, "--run-id", "head1-1"])
        assert_eq(r.returncode, 0, f"head1_repair rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, "head1-1")
        assert_eq(st["status"], "goal_met", "head1_repair status")
        assert_eq(st["best_metric"], 97, "head1_repair best_metric")
        assert_eq(st["rsi_wave"], 1, "head1_repair wave count")
        parent = git(repo, "rev-parse", f"{st['best_rev']}~1").stdout.strip()
        assert_eq(parent, git(repo, "rev-parse", "HEAD").stdout.strip(), "repair commit parent must be baseRev")


def test_wave_watchdog(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, base = make_repo(td)
        data = os.path.join(td, "data")
        cfg = base_config(repo, "timeout_salvage", max_waves=1)
        cfg["limits"].update(wave_timeout_s=1, turn_timeout_s=60)
        path = Path(td, "cfg.json")
        path.write_text(json.dumps(cfg))
        proc = run_zabotctl(zabotctl, data, ["rsi", "start", str(path), "--run-id", "watchdog"])
        assert proc.returncode == 3, (proc.stdout, proc.stderr)
        st = load_run_state(data, "watchdog")
        assert st["status"] == "stopped" and "limite da onda" in st["stop_reason"], st
        assert st.get("rsi_kept", 0) == 0 and st["best_rev"] == st["target_rev"] == base, st
        assert git(repo, "rev-parse", st["target_ref"]).stdout.strip() == base
        assert not Path(data, "runs/watchdog/integration").exists()
        assert load_journal_types(data, "watchdog").count("orchestration.rsi_wave_finished") == 1


def test_soft_timeout_caps_worker_turn(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, _ = make_repo(td)
        data = os.path.join(td, "data")
        cfg = base_config(repo, "timeout_salvage", max_waves=1)
        cfg["limits"]["turn_timeout_s"] = 60
        cfg["rsi"]["soft_timeout_s"] = 2
        cfg_path = os.path.join(td, "cfg.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump(cfg, f)
        r = run_zabotctl(zabotctl, data, ["rsi", "start", cfg_path, "--run-id", "soft-1"])
        assert_eq(r.returncode, 0, f"soft_timeout rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, "soft-1")
        assert_eq(st["status"], "goal_met", "soft_timeout status")
        assert_eq(st["best_metric"], 40, "soft_timeout best_metric")
        task = st["graph"]["tasks"][0]
        assert task["usage"]["duration_ms"] < 5000, task["usage"]
        events = load_journal_types(data, "soft-1")
        assert "orchestration.rsi_timeout_salvaged" in events, events


def test_task_budget_is_persisted_from_hub_args(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, _ = make_repo(td)
        data = os.path.join(td, "data")
        cfg = base_config(repo, "task_budget", max_waves=1)
        cfg_path = os.path.join(td, "cfg.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump(cfg, f)
        r = run_zabotctl(zabotctl, data, ["rsi", "start", cfg_path, "--run-id", "budgetfield-1"])
        assert_eq(r.returncode, 0, f"task_budget rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, "budgetfield-1")
        assert_eq(st["status"], "goal_met", "task_budget status")
        task = st["graph"]["tasks"][0]
        assert_eq(task.get("budget"), {"max_tokens": 1234, "max_cost_micros": 5000, "max_minutes": 1},
                  "task_budget persisted")


def test_worker_quota_failover_uses_new_profile_pool_key(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, _ = make_repo(td)
        data = os.path.join(td, "data")
        cfg = base_config(repo, "worker_quota_failover", max_waves=1)
        cfg["agents"]["worker2"] = {
            "agent": "opencode",
            "command": sys.executable,
            "args": ["-u", FAKE_AGENT, "--role", "worker", "--scenario", "worker_quota_failover", "--label", "w2"],
            "max_concurrent": 1,
        }
        cfg["roles"]["implement"] = {"agents": ["worker1", "worker2"], "assign": "failover"}
        cfg_path = os.path.join(td, "cfg.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump(cfg, f)
        r = run_zabotctl(zabotctl, data, ["rsi", "start", cfg_path, "--run-id", "wquota-1"])
        assert_eq(r.returncode, 0, f"worker_quota_failover rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, "wquota-1")
        assert_eq(st["status"], "goal_met", "worker_quota_failover status")
        assert_eq(st["best_metric"], 40, "worker_quota_failover best_metric")
        sessions = []
        with open(os.path.join(data, "runs", "wquota-1", "journal.jsonl"), encoding="utf-8") as f:
            for line in f:
                ev = json.loads(line)
                if ev.get("type") == "execution.session_opened":
                    sessions.append(ev.get("payload", {}))
        w2 = [s for s in sessions if s.get("agent_id") == "worker2"]
        assert w2, sessions
        assert all(s["session_id"].endswith("|worker2") for s in w2), w2


def test_orchestrator_quota_failover_keeps_prompt(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, _ = make_repo(td)
        data = os.path.join(td, "data")
        cfg = base_config(repo, "quota_failover", max_waves=1)
        cfg["agents"]["orch2"] = {
            "agent": "opencode",
            "command": sys.executable,
            "args": ["-u", FAKE_AGENT, "--role", "orchestrator", "--scenario", "quota_failover", "--label", "orch2"],
            "max_concurrent": 1,
        }
        cfg["roles"]["orchestrator"] = {"agents": ["orch", "orch2"], "assign": "failover"}
        cfg_path = os.path.join(td, "cfg.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump(cfg, f)
        r = run_zabotctl(zabotctl, data, ["rsi", "start", cfg_path, "--run-id", "quota-1"])
        assert_eq(r.returncode, 0, f"quota_failover rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, "quota-1")
        assert_eq(st["status"], "goal_met", "quota_failover status")
        assert_eq(st["best_metric"], 40, "quota_failover best_metric")
        assert_eq(st["orchestrator_turns"], 2, "quota_failover turns")


def test_measurement_budget(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, _ = make_repo(td)
        data = os.path.join(td, "data")
        cfg = base_config(repo, "measurement_budget", max_waves=1)
        cfg["limits"]["turn_timeout_s"] = 10
        cfg_path = os.path.join(td, "cfg.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump(cfg, f)
        r = run_zabotctl(zabotctl, data, ["rsi", "start", cfg_path, "--run-id", "budget-1"])
        assert_eq(r.returncode, 0, f"measurement_budget rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, "budget-1")
        assert_eq(st["status"], "goal_met", "measurement_budget status")
        assert_eq(st["best_metric"], 40, "measurement_budget best_metric")
        events = load_journal_types(data, "budget-1")
        assert "orchestration.rsi_timeout_salvaged" not in events, events
        task = [t for t in st["graph"]["tasks"] if t.get("wave") == 1][0]
        assert task["usage"]["duration_ms"] < 5000, task


def test_goal_met_cancels_slot_commands(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, _ = make_repo(td)
        verify = os.path.join(repo, "bench", "verify_slow.sh")
        with open(verify, "w", encoding="utf-8") as f:
            f.write("#!/bin/sh\n"
                    "if grep -q 'SCORE = 80' solver.py; then sleep 60; fi\n"
                    "exit 0\n")
        git(repo, "add", "-A")
        git(repo, "commit", "-q", "-m", "add slow verify")
        data = os.path.join(td, "data")
        cfg = base_config(repo, "parallel", max_waves=1)
        cfg["agents"]["worker1"]["max_concurrent"] = 2
        cfg["verify"] = {"command": "sh bench/verify_slow.sh", "timeout_s": 120, "retries": 0}
        cfg_path = os.path.join(td, "cfg.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump(cfg, f)
        t0 = time.monotonic()
        r = run_zabotctl(zabotctl, data, ["rsi", "start", cfg_path, "--run-id", "leak-1"])
        elapsed = time.monotonic() - t0
        assert_eq(r.returncode, 0, f"cancel_slot_commands rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, "leak-1")
        assert_eq(st["status"], "goal_met", "cancel_slot_commands status")
        assert_eq(st["best_metric"], 45, "cancel_slot_commands best_metric")
        leftovers = []
        for root_d, dirs, _ in os.walk(os.path.join(data, "workspaces")):
            for d in dirs:
                if d.startswith("zabot-slot-"):
                    leftovers.append(os.path.join(root_d, d))
        assert not leftovers, f"slot folder left behind after goal_met: {leftovers}"
        assert elapsed < 30, f"goal_met took {elapsed:.1f}s waiting for cancelled verify"


def test_worker_tool_budget_caps_microbenchmark_loop(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, _ = make_repo(td)
        data = os.path.join(td, "data")
        cfg = base_config(repo, "worker_tool_budget", max_waves=1)
        cfg["limits"]["turn_timeout_s"] = 60
        cfg["rsi"]["worker_max_tool_calls"] = 3
        cfg_path = os.path.join(td, "cfg.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump(cfg, f)
        t0 = time.monotonic()
        r = run_zabotctl(zabotctl, data, ["rsi", "start", cfg_path, "--run-id", "toolbudget-1"])
        elapsed = time.monotonic() - t0
        assert_eq(r.returncode, 0, f"worker_tool_budget rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, "toolbudget-1")
        assert_eq(st["status"], "goal_met", "worker_tool_budget status")
        assert_eq(st["best_metric"], 40, "worker_tool_budget best_metric")
        salvaged = []
        with open(os.path.join(data, "runs", "toolbudget-1", "journal.jsonl"), encoding="utf-8") as f:
            for line in f:
                ev = json.loads(line)
                if ev.get("type") == "orchestration.rsi_timeout_salvaged":
                    salvaged.append(ev.get("payload", {}))
        assert salvaged and salvaged[0].get("step_budget_exceeded") is True, salvaged
        task = st["graph"]["tasks"][0]
        assert task["usage"]["tool_calls"] >= 3, task["usage"]
        assert elapsed < 20, f"worker step budget took {elapsed:.1f}s"


def test_invalid_tool_args_rejected(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, _ = make_repo(td)
        data = os.path.join(td, "data")
        cfg = base_config(repo, "invalid_tool_args", max_waves=1)
        cfg_path = os.path.join(td, "cfg.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump(cfg, f)
        r = run_zabotctl(zabotctl, data, ["rsi", "start", cfg_path, "--run-id", "invalidargs-1"])
        assert_eq(r.returncode, 0, f"invalid_tool_args rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, "invalidargs-1")
        assert_eq(st["status"], "goal_met", "invalid_tool_args status")
        assert_eq(st["best_metric"], 40, "invalid_tool_args best_metric")


def test_timeout_salvage(zabotctl):
    with tempfile.TemporaryDirectory() as td:
        repo, _ = make_repo(td)
        data = os.path.join(td, "data")
        cfg = base_config(repo, "timeout_salvage", max_waves=1)
        cfg["limits"]["turn_timeout_s"] = 10
        cfg_path = os.path.join(td, "cfg.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump(cfg, f)
        r = run_zabotctl(zabotctl, data, ["rsi", "start", cfg_path, "--run-id", "timeout-1"])
        assert_eq(r.returncode, 0, f"timeout_salvage rc (stdout={r.stdout}\nstderr={r.stderr})")
        st = load_run_state(data, "timeout-1")
        assert_eq(st["status"], "goal_met", "timeout_salvage status")
        assert_eq(st["best_metric"], 40, "timeout_salvage best_metric")
        assert_eq(st["rsi_kept"], 1, "timeout_salvage kept")
        events = load_journal_types(data, "timeout-1")
        assert "orchestration.rsi_timeout_salvaged" in events, events
        head_solver = git(repo, "show", f"{st['target_ref']}:solver.py").stdout
        assert "SCORE = 40" in head_solver, head_solver


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--zabotctl", required=True)
    args = ap.parse_args()
    z = os.path.abspath(args.zabotctl)
    scenarios = (
        lambda: test_hill_climb(z),
        lambda: test_resume_wave(z),
        lambda: test_regression_rejection(z, "best_candidate"),
        lambda: test_regression_rejection(z, "wave_integrate"),
        lambda: test_tamper_protection(z),
        lambda: test_parallel_competing_pool(z),
        lambda: test_max_waves_limit(z),
        lambda: test_zero_json_cli_pool(z),
        lambda: test_head1_repair_collapses_commit(z),
        lambda: test_measurement_budget(z),
        lambda: test_goal_met_cancels_slot_commands(z),
        lambda: test_worker_tool_budget_caps_microbenchmark_loop(z),
        lambda: test_invalid_tool_args_rejected(z),
        lambda: test_timeout_salvage(z),
        lambda: test_orchestrator_quota_failover_keeps_prompt(z),
        lambda: test_worker_quota_failover_uses_new_profile_pool_key(z),
        lambda: test_task_budget_is_persisted_from_hub_args(z),
        lambda: test_soft_timeout_caps_worker_turn(z),
        lambda: test_wave_watchdog(z),
    )
    for fn in scenarios:
        fn()
    print(f"rsi_e2e: OK ({len(scenarios)}/{len(scenarios)} scenarios)")


if __name__ == "__main__":
    main()
