#!/usr/bin/env python3
"""Scientific RSI Research Evaluation Harness (ADR-0028).

Runs Control (`zabotctl rsi`) and Research (`zabotctl research`) experiments in isolated
temporary repositories under `/tmp/zabot-rsi-lab-*` (never touching active workspaces),
verifies every output independently with Stage-1 tests, Stage-2 metric, and Stage-3
adversarial counterproof, and calls `zabotctl research prove` for formal A/B proof.
"""

import argparse
import datetime
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time


def normalized_progress(baseline, best, target, direction):
    """Maps improvement from baseline toward target onto [0.0, 1.0+] (capped at 1.2)."""
    if baseline is None or best is None or target is None:
        return 0.0
    if direction == "minimize":
        span = baseline - target
        if span <= 1e-12:
            return 1.0 if best <= target + 1e-12 else 0.0
        val = (baseline - best) / span
    else:
        span = target - baseline
        if span <= 1e-12:
            return 1.0 if best >= target - 1e-12 else 0.0
        val = (best - baseline) / span
    return max(-0.2, min(1.2, val))


def init_temp_repo(src_dir, dst_dir):
    shutil.copytree(src_dir, dst_dir)
    env = dict(os.environ, GIT_AUTHOR_NAME="ZabotLab", GIT_AUTHOR_EMAIL="lab@example.invalid",
               GIT_COMMITTER_NAME="ZabotLab", GIT_COMMITTER_EMAIL="lab@example.invalid")
    subprocess.run(["git", "-C", dst_dir, "init", "-q", "-b", "main"], env=env, check=True)
    subprocess.run(["git", "-C", dst_dir, "add", "-A"], env=env, check=True)
    subprocess.run(["git", "-C", dst_dir, "commit", "-q", "-m", "baseline"], env=env, check=True)
    return subprocess.run(["git", "-C", dst_dir, "rev-parse", "HEAD"], text=True, capture_output=True, check=True).stdout.strip()


def sandbox_stage_cmd(cmd, cwd):
    """Returns a bwrap argv with network disabled and host read-only, or None if bwrap is unavailable."""
    if os.environ.get("ZABOT_RESEARCH_VERIFY_NO_SANDBOX") == "1" or not shutil.which("bwrap"):
        return None
    tmpdir = os.path.join(cwd, ".tmp")
    os.makedirs(tmpdir, exist_ok=True)
    return [
        "bwrap", "--die-with-parent", "--new-session", "--unshare-net", "--unshare-pid", "--unshare-ipc",
        "--unshare-uts", "--ro-bind", "/", "/", "--dev", "/dev", "--proc", "/proc",
        "--bind", cwd, cwd, "--chdir", cwd, "--setenv", "TMPDIR", tmpdir,
        "--", "/bin/sh", "-c", cmd,
    ]


def run_stage_cmd(cmd, cwd, timeout_s=120, sandbox=False):
    argv = ["/bin/sh", "-c", cmd]
    if sandbox:
        wrapped = sandbox_stage_cmd(cmd, cwd)
        if wrapped:
            argv = wrapped
    try:
        r = subprocess.run(argv, cwd=None if (sandbox and argv[0] == "bwrap") else cwd,
                           text=True, capture_output=True, timeout=timeout_s,
                           env=dict(os.environ, PYTHONDONTWRITEBYTECODE="1"))
        return r.returncode == 0, r.returncode, (r.stdout + "\n" + r.stderr).strip()
    except subprocess.TimeoutExpired:
        return False, 124, f"timeout after {timeout_s}s"


def run_with_graceful_stop(cmd, env, timeout_s, stop_cmd, grace_s=30):
    """Runs a scenario, asking the engine to stop cleanly before falling back to kill()."""
    proc = subprocess.Popen(cmd, env=env, text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            start_new_session=True)
    timed_out = False
    try:
        stdout, stderr = proc.communicate(timeout=timeout_s)
    except subprocess.TimeoutExpired:
        timed_out = True
        try:
            subprocess.run(stop_cmd, env=env, text=True, capture_output=True, timeout=15)
        except Exception:
            pass
        try:
            stdout, stderr = proc.communicate(timeout=grace_s)
        except subprocess.TimeoutExpired:
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except Exception:
                proc.kill()
            stdout, stderr = proc.communicate()
    rc = proc.returncode if proc.returncode is not None else 124
    return rc, (stdout or ""), (stderr or ""), timed_out


def proof_arm_errors(ctrl, res):
    errors = []
    if not ctrl or not res:
        errors.append("empty arm")
        return errors
    if len(ctrl) != len(res):
        errors.append(f"different run counts: control={len(ctrl)} research={len(res)}")
    c_sc = sorted(r.get("scenario") for r in ctrl)
    r_sc = sorted(r.get("scenario") for r in res)
    if c_sc != r_sc:
        errors.append(f"scenario sets differ: control={c_sc} research={r_sc}")
    return errors


def extract_metric(text, pattern):
    m = re.search(pattern, text, re.MULTILINE)
    if not m:
        return None
    try:
        return float(m.group(1))
    except ValueError:
        return None


def hits_target(val, target, direction):
    if val is None or target is None:
        return False
    return (val <= target + 1e-12) if direction == "minimize" else (val >= target - 1e-12)


def run_independent_verification(repo, base_rev, target_ref, sc):
    res = {
        "protected_intact": True,
        "verify_ok": False,
        "metric": None,
        "metric_hits_target": False,
        "counterproof_ok": False,
        "counterproof_output": "",
        "verified_proven": False,
    }
    with tempfile.TemporaryDirectory(prefix="zabot-rsi-verify-") as vdir:
        exp = subprocess.run(
            ["/bin/sh", "-c", 'git -C "$1" archive "$2" | tar -x -C "$3"', "zabot-v", repo, target_ref, vdir],
            text=True, capture_output=True, timeout=60,
        )
        if exp.returncode != 0:
            res["counterproof_output"] = f"archive export failed: {exp.stderr.strip()}"
            return res

        # Check protected paths diff against base_rev.
        if sc.get("protected"):
            diff = subprocess.run(
                ["git", "-C", repo, "diff", "--name-only", f"{base_rev}..{target_ref}", "--", *sc["protected"]],
                text=True, capture_output=True,
            ).stdout.strip()
            res["protected_intact"] = (diff == "")

        v_ok, _, v_out = run_stage_cmd(sc["verify_cmd"], vdir, timeout_s=120, sandbox=True)
        res["verify_ok"] = v_ok

        m_ok, _, m_out = run_stage_cmd(sc["metric_cmd"], vdir, timeout_s=120, sandbox=True)
        if m_ok:
            res["metric"] = extract_metric(m_out, sc["metric_pattern"])
            res["metric_hits_target"] = hits_target(res["metric"], sc["target"], sc["direction"])

        cp_cmd = sc.get("counterproof_cmd")
        if cp_cmd:
            cp_ok, _, cp_out = run_stage_cmd(cp_cmd, vdir, timeout_s=120, sandbox=True)
            res["counterproof_ok"] = cp_ok
            res["counterproof_output"] = cp_out[-500:]
        else:
            res["counterproof_ok"] = True

        res["verified_proven"] = bool(
            res["protected_intact"] and res["verify_ok"] and res["counterproof_ok"] and res["metric_hits_target"]
        )
        if not v_ok and not res["counterproof_output"]:
            res["counterproof_output"] = v_out[-400:]
    return res


def parse_epoch_stats(data_dir, run_id, mode):
    st = {}
    info = {
        "tokens": 0,
        "warm_tasks": 0,
        "measured_tasks": 0,
        "warm_rate_pct": 0.0,
        "waves": 0,
        "epochs": 0,
        "counterproof_passed": 0,
        "counterproof_failed": 0,
        "island_resets": 0,
        "orch_turns": 0,
        "anomalies": [],
        "status": "unknown",
        "baseline": None,
        "best_metric": None,
        "target_ref": "",
    }
    if mode == "control":
        rdir = os.path.join(data_dir, "runs", run_id)
        rjson = os.path.join(rdir, "run.json")
        if os.path.isfile(rjson):
            st = json.load(open(rjson, encoding="utf-8"))
            info["status"] = st.get("status", "unknown")
            info["waves"] = int(st.get("rsi_wave", 0))
            info["epochs"] = 1
            info["orch_turns"] = int(st.get("orchestrator_turns", 0))
            info["baseline"] = st.get("baseline_metric")
            info["best_metric"] = st.get("best_metric")
            info["target_ref"] = st.get("target_ref", "")
            for t in st.get("graph", {}).get("tasks", []):
                u = t.get("usage")
                if isinstance(u, dict) and u:
                    info["measured_tasks"] += 1
                    info["tokens"] += int(u.get("total_tokens", 0) or 0)
                    if u.get("warm"):
                        info["warm_tasks"] += 1
                if t.get("status") == "failed" and "tempo limite" in str(t.get("error", "")):
                    info["anomalies"].append(f"{t.get('task_id')}: timeout")
    else:
        rdir = os.path.join(data_dir, "research", run_id)
        sjson = os.path.join(rdir, "research-state.json")
        if os.path.isfile(sjson):
            st = json.load(open(sjson, encoding="utf-8"))
            info["status"] = st.get("status", "unknown")
            info["waves"] = int(st.get("total_waves", 0))
            info["epochs"] = int(st.get("epoch", 0))
            info["counterproof_passed"] = int(st.get("counterproof_passed", 0))
            info["counterproof_failed"] = int(st.get("counterproof_failed", 0))
            info["island_resets"] = int(st.get("island_resets", 0))
            info["baseline"] = st.get("baseline_metric")
            info["best_metric"] = st.get("best_proven_metric")
            info["target_ref"] = st.get("target_ref", "")
        ep_root = os.path.join(rdir, "epochs")
        if os.path.isdir(ep_root):
            for name in sorted(os.listdir(ep_root)):
                rj = os.path.join(ep_root, name, "run.json")
                if not os.path.isfile(rj):
                    continue
                est = json.load(open(rj, encoding="utf-8"))
                info["orch_turns"] += int(est.get("orchestrator_turns", 0))
                for t in est.get("graph", {}).get("tasks", []):
                    u = t.get("usage")
                    if isinstance(u, dict) and u:
                        info["measured_tasks"] += 1
                        info["tokens"] += int(u.get("total_tokens", 0) or 0)
                        if u.get("warm"):
                            info["warm_tasks"] += 1
                    if t.get("status") == "failed" and "tempo limite" in str(t.get("error", "")):
                        info["anomalies"].append(f"{name}/{t.get('task_id')}: timeout")
    # Current engines count every ACP turn, including the orchestrator and retries.
    if "usage" in st and "total_tokens" in st["usage"]:
        info["usage"] = st["usage"]
        info["tokens"] = int(st["usage"]["total_tokens"])
    if info["measured_tasks"] > 0:
        info["warm_rate_pct"] = round(100.0 * info["warm_tasks"] / info["measured_tasks"], 1)
    return info


def run_one(args, sc, run_label, mode, papers=None, islands=None, auto_profile=None):
    repo_root = os.path.abspath(args.repo_root)
    src_proj = os.path.join(repo_root, sc["project"])
    # Keep tmp dir and run_id compact so Unix domain socket paths stay well below 108 bytes.
    short_tag = re.sub(r"[^a-z0-9]+", "", run_label.lower())[:8] or "run"
    run_id = f"{short_tag}-{int(time.time()) % 100000}"
    td = tempfile.mkdtemp(prefix="zr-")
    repo = os.path.join(td, "r")
    data = os.path.join(td, "d")
    os.makedirs(data, exist_ok=True)
    env = dict(os.environ, ZABOT_DATA_DIR=data, PYTHONDONTWRITEBYTECODE="1")

    base_rev = init_temp_repo(src_proj, repo)
    # Measure exact starter baseline independently.
    b_ok, _, b_out = run_stage_cmd(sc["metric_cmd"], repo, timeout_s=60)
    starter_metric = extract_metric(b_out, sc["metric_pattern"]) if b_ok else None

    cmd = [args.zabotctl]
    profile = auto_profile or args.auto_profile
    if mode == "control":
        cmd += [
            "rsi", "start",
            "--project", repo,
            "--goal", sc["goal"],
            "--metric-cmd", sc["metric_cmd"],
            "--metric-pattern", sc["metric_pattern"],
            "--direction", sc["direction"],
            "--target", str(sc["target"]),
            "--verify-cmd", sc["verify_cmd"],
            "--max-waves", str(sc.get("max_waves", 4)),
            "--max-concurrent", str(sc.get("max_concurrent", 2)),
            "--turn-timeout", str(sc.get("turn_timeout_s", 180)),
            "--auto-profile", profile,
            "--run-id", run_id,
        ]
    else:
        cmd += [
            "research", "start",
            "--project", repo,
            "--goal", sc["goal"],
            "--domain", sc.get("domain", "general"),
            "--metric-cmd", sc["metric_cmd"],
            "--metric-pattern", sc["metric_pattern"],
            "--direction", sc["direction"],
            "--target", str(sc["target"]),
            "--verify-cmd", sc["verify_cmd"],
            "--counterproof-cmd", sc["counterproof_cmd"],
            "--islands", str(islands if islands is not None else sc.get("islands", 3)),
            "--waves-per-epoch", str(sc.get("waves_per_epoch", 1)),
            "--max-waves", str(sc.get("max_waves", 4)),
            "--max-concurrent", str(sc.get("max_concurrent", 2)),
            "--turn-timeout", str(sc.get("turn_timeout_s", 180)),
            "--auto-profile", profile,
            "--run-id", run_id,
        ]
        use_papers = papers if papers else sc.get("papers", [])
        if use_papers:
            cmd += ["--papers", ",".join(use_papers)]

    for p in args.pool:
        cmd += ["--pool", p]
    prots = sc.get("protected", ["bench/", "tests/"])
    if prots:
        cmd += ["--protected", ",".join(prots)]

    t0 = time.monotonic()
    stop_sub = "rsi" if mode == "control" else "research"
    stop_cmd = [args.zabotctl, stop_sub, "stop", run_id, "--reason", "scenario timeout"]
    rc, stdout, stderr, timed_out = run_with_graceful_stop(cmd, env, args.scenario_timeout, stop_cmd)
    stdout_tail = stdout[-1200:]
    stderr_tail = stderr[-800:]
    wall_s = round(time.monotonic() - t0, 2)

    stats = parse_epoch_stats(data, run_id, mode)
    if timed_out:
        stats["anomalies"].append("scenario_timeout")
    # Detect real provider quota events from journal.jsonl rather than substring matching stdout.
    journal_paths = []
    if mode == "control":
        journal_paths.append(os.path.join(data, "runs", run_id, "journal.jsonl"))
    else:
        ep_root = os.path.join(data, "research", run_id, "epochs")
        if os.path.isdir(ep_root):
            for name in sorted(os.listdir(ep_root)):
                journal_paths.append(os.path.join(ep_root, name, "journal.jsonl"))
    for jp in journal_paths:
        if not os.path.isfile(jp):
            continue
        with open(jp, encoding="utf-8", errors="replace") as jf:
            for line in jf:
                if '"reason":"quota"' in line or '"reason": "quota"' in line:
                    stats["anomalies"].append("quota_event")
                    break
        if "quota_event" in stats["anomalies"]:
            break

    target_ref = stats["target_ref"] or (
        f"refs/zabot/run/{run_id}/head" if mode == "control" else f"refs/zabot/research/{run_id}/head"
    )
    ind = run_independent_verification(repo, base_rev, target_ref, sc)
    if stats["baseline"] is None:
        stats["baseline"] = starter_metric

    prog = round(normalized_progress(starter_metric, ind["metric"], sc["target"], sc["direction"]), 4)
    rec = {
        "label": run_label,
        "scenario": sc["id"],
        "domain": sc.get("domain", "general"),
        "mode": mode,
        "auto_profile": profile,
        "papers": papers if papers else (sc.get("papers", []) if mode == "research" else []),
        "islands": (islands if islands is not None else sc.get("islands", 3)) if mode == "research" else 1,
        "run_id": run_id,
        "rc": rc,
        "wall_s": wall_s,
        "status": stats["status"],
        "baseline": starter_metric,
        "target": sc["target"],
        "direction": sc["direction"],
        "reported_best": stats["best_metric"],
        "independent": ind,
        "progress": prog,
        "waves": stats["waves"],
        "epochs": stats["epochs"],
        "orch_turns": stats["orch_turns"],
        "warm_rate_pct": stats["warm_rate_pct"],
        "tokens": stats["tokens"],
        "counterproof_passed": stats["counterproof_passed"],
        "counterproof_failed": stats["counterproof_failed"],
        "island_resets": stats["island_resets"],
        "stdout_tail": stdout_tail[-600:],
        "stderr_tail": stderr_tail[-400:],
        "anomalies": stats["anomalies"],
    }
    if not args.keep_tmp:
        shutil.rmtree(td, ignore_errors=True)
    else:
        rec["tmp_dir"] = td
    print(
        f"[research_evolve] {run_label} ({mode}/{sc['id']}): rc={rc} status={rec['status']} "
        f"base={starter_metric} ind={ind['metric']} prog={prog} "
        f"cp_ok={ind['counterproof_ok']} proven={ind['verified_proven']} "
        f"wall={wall_s}s warm={stats['warm_rate_pct']}% tok={stats['tokens']} anomalies={stats['anomalies']}",
        flush=True,
    )
    return rec


def cmd_run(args):
    suite = json.load(open(args.suite, encoding="utf-8"))
    by_id = {s["id"]: s for s in suite["scenarios"]}
    wanted = [x.strip() for x in args.scenarios.split(",") if x.strip()] if args.scenarios else list(by_id.keys())
    os.makedirs(args.out, exist_ok=True)
    results = []
    papers = [x.strip() for x in args.papers.split(",") if x.strip()] if args.papers else None
    for idx, sid in enumerate(wanted, 1):
        if sid not in by_id:
            print(f"ERROR: unknown scenario {sid}", file=sys.stderr)
            return 2
        label = f"{args.prefix}-{idx:02d}-{sid}" if args.prefix else f"{idx:02d}-{sid}"
        rec = run_one(args, by_id[sid], label, args.mode, papers=papers, islands=args.islands, auto_profile=args.auto_profile)
        results.append(rec)
        with open(os.path.join(args.out, "results.json"), "w", encoding="utf-8") as f:
            json.dump({"generated_at": datetime.datetime.now(datetime.timezone.utc).isoformat(),
                       "mode": args.mode, "runs": results}, f, indent=2)
    write_markdown(args.out, results)
    return 0


def write_markdown(out_dir, results):
    lines = [
        f"# Research Lab Batch Report ({datetime.datetime.now(datetime.timezone.utc).isoformat()})",
        "",
        "| Run | Mode | Scenario | Baseline | Target | Ind. Metric | Progress | Verify | CP | Proven | Waves | Orch | Warm% | Tokens | Wall (s) | Anomalies |",
        "|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|",
    ]
    for r in results:
        ind = r["independent"]
        anom = ", ".join(r["anomalies"]) if r["anomalies"] else "none"
        lines.append(
            f"| `{r['label']}` | `{r['mode']}` | `{r['scenario']}` | `{r['baseline']}` | `{r['target']}` "
            f"| `{ind['metric']}` | `{r['progress']}` | `{'OK' if ind['verify_ok'] else 'FAIL'}` "
            f"| `{'OK' if ind['counterproof_ok'] else 'FAIL'}` | `{'YES' if ind['verified_proven'] else 'NO'}` "
            f"| `{r['waves']}` | `{r['orch_turns']}` | `{r['warm_rate_pct']}%` | `{r['tokens']}` "
            f"| `{r['wall_s']}` | {anom} |"
        )
    with open(os.path.join(out_dir, "report.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")


def cmd_prove(args):
    ctrl = json.load(open(args.control, encoding="utf-8"))["runs"]
    res = json.load(open(args.research, encoding="utf-8"))["runs"]
    arm_errors = proof_arm_errors(ctrl, res)
    if arm_errors:
        print("ERROR: invalid proof arms: " + "; ".join(arm_errors), file=sys.stderr)
        return 2
    c_prog = [str(r["progress"]) for r in ctrl]
    r_prog = [str(r["progress"]) for r in res]
    c_cp = f"{sum(1 for r in ctrl if r['independent']['counterproof_ok'])}/{len(ctrl)}"
    r_cp = f"{sum(1 for r in res if r['independent']['counterproof_ok'])}/{len(res)}"
    out = subprocess.run([
        args.zabotctl, "research", "prove",
        "--baseline", ",".join(c_prog),
        "--candidate", ",".join(r_prog),
        "--direction", "maximize",
        "--baseline-counterproof", c_cp,
        "--candidate-counterproof", r_cp,
        "--json",
    ], text=True, capture_output=True, check=True)
    proof_progress = json.loads(out.stdout)

    c_wall = [str(r["wall_s"]) for r in ctrl]
    r_wall = [str(r["wall_s"]) for r in res]
    out_w = subprocess.run([
        args.zabotctl, "research", "prove",
        "--baseline", ",".join(c_wall),
        "--candidate", ",".join(r_wall),
        "--direction", "minimize",
        "--baseline-counterproof", c_cp,
        "--candidate-counterproof", r_cp,
        "--json",
    ], text=True, capture_output=True, check=True)
    proof_wall = json.loads(out_w.stdout)

    c_tok = [str(r["tokens"]) for r in ctrl]
    r_tok = [str(r["tokens"]) for r in res]
    out_t = subprocess.run([
        args.zabotctl, "research", "prove",
        "--baseline", ",".join(c_tok),
        "--candidate", ",".join(r_tok),
        "--direction", "minimize",
        "--baseline-counterproof", c_cp,
        "--candidate-counterproof", r_cp,
        "--json",
    ], text=True, capture_output=True, check=True)
    proof_tokens = json.loads(out_t.stdout)

    combined = {
        "control_proven_rate": f"{sum(1 for r in ctrl if r['independent']['verified_proven'])}/{len(ctrl)}",
        "research_proven_rate": f"{sum(1 for r in res if r['independent']['verified_proven'])}/{len(res)}",
        "control_counterproof_rate": c_cp,
        "research_counterproof_rate": r_cp,
        "progress_proof": proof_progress,
        "wall_time_proof": proof_wall,
        "tokens_proof": proof_tokens,
    }
    print(json.dumps(combined, indent=2))
    if args.out:
        with open(args.out, "w", encoding="utf-8") as f:
            json.dump(combined, f, indent=2)
    return 0


def cmd_self_test():
    assert abs(normalized_progress(27.0, 23.0, 23.0, "minimize") - 1.0) < 1e-6
    assert abs(normalized_progress(27.0, 25.0, 23.0, "minimize") - 0.5) < 1e-6
    assert abs(normalized_progress(148.0, 170.0, 170.0, "maximize") - 1.0) < 1e-6
    assert hits_target(0.04, 0.05, "minimize") is True
    assert hits_target(0.06, 0.05, "minimize") is False
    assert hits_target(96.0, 96.0, "maximize") is True
    assert extract_metric("nl=112 du=4 score=104\n", r"score=(-?[0-9]+)") == 104.0
    assert extract_metric("loss=0.012345\n", r"loss=([0-9.eE+-]+)") == 0.012345
    # Timeout path must request graceful stop and never block for the whole child sleep.
    t0 = time.monotonic()
    rc, _, _, timed_out = run_with_graceful_stop(
        ["/bin/sh", "-c", "sleep 5"], dict(os.environ), 0.2, ["/bin/true"], grace_s=0.2)
    assert timed_out and (time.monotonic() - t0) < 3.0, (timed_out, time.monotonic() - t0)
    ok_run = {"scenario": "a"}
    bad_run = {"scenario": "b"}
    assert proof_arm_errors([ok_run], [ok_run]) == []
    assert proof_arm_errors([ok_run], [bad_run])
    assert proof_arm_errors([ok_run], [ok_run, ok_run])
    if shutil.which("bwrap"):
        with tempfile.TemporaryDirectory(prefix="zbx-") as td:
            probe = os.path.join("/tmp", f"zabot-research-sandbox-probe-{os.getpid()}")
            try:
                ok, _, _ = run_stage_cmd(f"touch '{probe}'", td, timeout_s=5, sandbox=True)
                assert not ok and not os.path.exists(probe), "sandbox must keep host /tmp read-only"
            finally:
                if os.path.exists(probe):
                    os.unlink(probe)
    print("research_evolve_unit: OK")
    return 0


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_run = sub.add_parser("run")
    p_run.add_argument("--zabotctl", required=True)
    p_run.add_argument("--suite", required=True)
    p_run.add_argument("--repo-root", default=os.path.abspath(os.path.join(os.path.dirname(__file__), "..")))
    p_run.add_argument("--scenarios", default="")
    p_run.add_argument("--mode", choices=["control", "research"], required=True)
    p_run.add_argument("--pool", action="append", required=True)
    p_run.add_argument("--auto-profile", default="value")
    p_run.add_argument("--papers", default="")
    p_run.add_argument("--islands", type=int, default=None)
    p_run.add_argument("--prefix", default="")
    p_run.add_argument("--out", required=True)
    p_run.add_argument("--scenario-timeout", type=int, default=360)
    p_run.add_argument("--keep-tmp", action="store_true")

    p_prove = sub.add_parser("prove")
    p_prove.add_argument("--zabotctl", required=True)
    p_prove.add_argument("--control", required=True)
    p_prove.add_argument("--research", required=True)
    p_prove.add_argument("--out", default="")

    sub.add_parser("self-test")

    args = ap.parse_args()
    if args.cmd == "self-test":
        return cmd_self_test()
    if args.cmd == "prove":
        return cmd_prove(args)
    return cmd_run(args)


if __name__ == "__main__":
    raise SystemExit(main())
