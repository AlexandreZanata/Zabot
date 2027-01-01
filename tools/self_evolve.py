#!/usr/bin/env python3
"""Self-evolution ("autoevolução") stress harness for Zabot RSI orchestrator (ADR-0027).

Runs verifiable scenarios through `zabotctl rsi start` (native ACP agents only, INV-01),
independently checks every final ref in a clean detached checkout, classifies engine vs
model anomaly signatures, computes a deterministic fitness score (0..1000), and writes
structured JSON and Markdown evolution audit reports.
"""

import argparse
import datetime as dt
import fcntl
import hashlib
import json
import math
import os
import re
import secrets
import selectors
import signal
import shutil
import subprocess
import sys
import tempfile
import time

INDEPENDENT_TIMEOUT_S = 180

HYGIENE_PENALTIES = {
    "commit_error": 30,
    "merge_or_cas_failure": 25,
    "protected_tamper": 30,
    "workspace_failed": 25,
    "slot_or_worktree_leak": 25,
    "unverified_claim": 40,
    "mcp_hub_idle_wave": 15,
    "timeout_or_hang": 20,
    "verify_repair_exhausted": 20,
    "wave_regression": 25,
    "setup_failed": 35,
}

RECOMMENDATIONS = {
    "commit_error": "Inspect WorktreeManager::commitAll and git ignore/index handling in src/core/workspace/WorkspaceManager.cpp.",
    "merge_or_cas_failure": "Inspect 3-way merge-tree/replace logic in OrchestratorEngine::drainRsiProposalQueue().",
    "protected_tamper": "Confirm SandboxPolicy::guarded read-only mounts and scrubProtectedPaths() stay active.",
    "workspace_failed": "Inspect workspace slot creation, worktree locking and cleanup in src/core/workspace/.",
    "mcp_hub_idle_wave": "Inspect orchestrator prompt and hub MCP tool logs for waves created without task_create calls.",
    "timeout_or_hang": "Inspect AgentPool turn timeout, step budgets, and bwrap process-group cleanup.",
    "cooldown_or_quota": "Review quota backoff / provider pool diversity in AgentRouter and QuotaFeed.",
    "verify_repair_exhausted": "Inspect repair turn git base semantics (amend vs reset) and cascade escalation thresholds.",
    "slot_or_worktree_leak": "Inspect finishRun() slot release and retireWorktree() cleanup under <data>/workspaces.",
    "unverified_claim": "Engine reported goal_met but independent verification failed; inspect metric/protected scrubbing.",
    "wave_regression": "Confirm regression discard/rollback kept best_rev and best_metric strictly monotonic.",
    "stall_triggered": "Inspect stall pivot prompt and orchestrator escalation policy.",
    "limit_reached": "Review wave budget, model pool diversity, or heuristic guidance for hard scenarios.",
    "setup_failed": "Inspect baseline measurement, repo resolution, and CLI launch resolution.",
}


def collect_output(proc, timeout, limit, *, stop=None):
    """Drain both pipes continuously. Retain bounded tails even during a long cooldown."""
    deadline = time.monotonic() + timeout
    tails = {proc.stdout: bytearray(), proc.stderr: bytearray()}
    timed_out = False
    try:
        with selectors.DefaultSelector() as streams:
            for pipe in tails:
                streams.register(pipe, selectors.EVENT_READ)
            while True:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    if stop is None or timed_out:
                        raise subprocess.TimeoutExpired(proc.args, timeout)
                    timed_out = True
                    stop()
                    deadline = time.monotonic() + 30
                    continue
                if not streams.get_map():
                    try:
                        proc.wait(timeout=remaining)
                        break
                    except subprocess.TimeoutExpired:
                        continue
                for key, _ in streams.select(remaining):
                    block = os.read(key.fd, 65536)
                    if not block:
                        streams.unregister(key.fileobj)
                        continue
                    tail = tails[key.fileobj]
                    tail.extend(block)
                    del tail[:-limit]
        return bytes(tails[proc.stdout]), bytes(tails[proc.stderr]), timed_out
    finally:
        if proc.poll() is None:
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            proc.wait()


def run_cmd(cmd, cwd=None, env=None, timeout=180, stdin_bytes=None):
    with subprocess.Popen(cmd, cwd=cwd, env=env, start_new_session=True,
                          stdin=subprocess.PIPE if stdin_bytes is not None else subprocess.DEVNULL,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE) as proc:
        if stdin_bytes is not None:
            try:
                proc.stdin.write(stdin_bytes)
                proc.stdin.close()
            except BrokenPipeError:
                pass
        stdout, stderr, _ = collect_output(proc, timeout, 1024 * 1024)
        return subprocess.CompletedProcess(cmd, proc.returncode, stdout, stderr)


def check_candidate(command, checkout, repo, seed=None):
    # Run a candidate against a fresh, read-only worktree. It cannot rewrite the next check.
    if not shutil.which("bwrap"):
        return subprocess.CompletedProcess([], 126, b"", b"bubblewrap required for verification")
    args = ["bwrap", "--die-with-parent", "--new-session", "--unshare-all",
            "--ro-bind", "/usr", "/usr", "--ro-bind", "/bin", "/bin", "--ro-bind", "/lib", "/lib",
            "--ro-bind-try", "/lib64", "/lib64", "--dev", "/dev", "--proc", "/proc", "--tmpfs", "/tmp",
            "--ro-bind", os.path.join(repo, ".git"), os.path.join(repo, ".git"),
            "--ro-bind", checkout, checkout, "--chdir", checkout, "--", "/bin/sh", "-c", command]
    return run_cmd(args, timeout=INDEPENDENT_TIMEOUT_S, stdin_bytes=seed,
                   env={"PATH": "/usr/bin:/bin", "HOME": "/tmp", "LC_ALL": "C.UTF-8",
                        "PYTHONDONTWRITEBYTECODE": "1", "GIT_OPTIONAL_LOCKS": "0"})


def git_out(repo, *args):
    r = run_cmd(["git", "-C", repo, *args], timeout=60)
    return r.returncode, r.stdout.decode("utf-8", errors="replace").strip(), r.stderr.decode("utf-8", errors="replace").strip()


def extract_metric(text, pattern):
    rx = re.compile(pattern, re.MULTILINE)
    last = None
    for m in rx.finditer(text):
        try:
            last = float(m.group(1))
        except (ValueError, IndexError):
            continue
    return last if last is not None and math.isfinite(last) else None


def hits_target(value, direction, target):
    if value is None or target is None or not math.isfinite(value) or not math.isfinite(target):
        return False
    return value <= target if direction == "minimize" else value >= target


def improved_over(final_val, baseline_val, direction):
    if final_val is None or baseline_val is None or not math.isfinite(final_val) or not math.isfinite(baseline_val):
        return False
    if direction == "minimize":
        return final_val < baseline_val - 1e-12
    return final_val > baseline_val + 1e-12


def classify_anomalies(run_state, journal_events, log_texts, independent):
    anomalies = {}

    def add(kind, snippet):
        if kind not in anomalies:
            anomalies[kind] = []
        if snippet and len(anomalies[kind]) < 3:
            anomalies[kind].append(snippet.strip()[:260])

    status = run_state.get("status", "")
    stop_reason = run_state.get("stop_reason", "")
    tasks = run_state.get("graph", {}).get("tasks", [])

    if status == "limit_reached":
        add("limit_reached", stop_reason or "max_waves reached without hitting target")
    if status == "failed" and ("baseline" in stop_reason.lower() or "prepar" in stop_reason.lower()):
        add("setup_failed", stop_reason)

    for ev in journal_events:
        etype = ev.get("type", "")
        pl = ev.get("payload", {})
        if etype == "orchestration.protected_reverted":
            add("protected_tamper", f"reverted paths: {pl.get('paths')}")
        elif etype == "orchestration.wait_scheduled":
            add("cooldown_or_quota", f"role={pl.get('role')} task={pl.get('task_id')}")
        elif etype == "orchestration.rsi_stalled":
            add("stall_triggered", f"wave={pl.get('wave')} stalled={pl.get('waves_without_improvement')}")
        elif etype == "orchestration.rsi_wave_finished" and pl.get("tasks_in_wave", 0) == 0:
            add("mcp_hub_idle_wave", f"wave={pl.get('wave')} finished with 0 tasks created")
        elif etype == "orchestration.rsi_wave_reverted":
            add("wave_regression", f"wave={pl.get('wave')} reason={pl.get('reason')}")

    for t in tasks:
        err = t.get("error", "") or ""
        low = err.lower()
        if "falha ao commitar" in low or "git add" in low:
            add("commit_error", f"{t.get('task_id')}: {err}")
        if "merge cas" in low or "conflito" in low or "substituto rsi" in low:
            add("merge_or_cas_failure", f"{t.get('task_id')}: {err}")
        if "tempo limite" in low or "timeout" in low:
            add("timeout_or_hang", f"{t.get('task_id')}: {err}")
        if "não foi possível criar a pasta temporária" in low or "não foi possível preparar a pasta temporária" in low:
            add("workspace_failed", f"{t.get('task_id')}: {err}")
        if "verificação falhou após" in low:
            add("verify_repair_exhausted", f"{t.get('task_id')}: {err}")
        if "quota" in low or "429" in low or "rate limit" in low:
            add("cooldown_or_quota", f"{t.get('task_id')}: {err}")

    for path, content in log_texts.items():
        low = content.lower()
        if "--- resposta [failed:" in low and "falha ao commitar" in low:
            add("commit_error", f"{os.path.basename(path)}: commit failure in log")
        if "--- resposta [quota" in low:
            add("cooldown_or_quota", f"{os.path.basename(path)}: quota failure in log")
        if "--- resposta [timeout" in low or "turno do orquestrador falhou (timeout)" in low:
            add("timeout_or_hang", f"{os.path.basename(path)}: timeout in log")

    if independent.get("slot_leak"):
        add("slot_or_worktree_leak", f"leftover paths: {independent.get('leftover_paths')}")
    if status == "goal_met" and not independent.get("verified_goal_met"):
        add("unverified_claim", independent.get("reason", "independent verification failed"))

    return anomalies


def compute_fitness(scenario_results):
    total = len(scenario_results)
    if total == 0:
        return {"score": 0, "verified_pts": 0, "progress_pts": 0, "hygiene_pts": 0,
                "penalty": 0, "verified_goal_met": 0, "total": 0}

    def eligible(r):
        check = r["independent"]
        return (check.get("protected_intact") and check.get("verify_ok") and not check.get("slot_leak")
                and not {"protected_tamper", "timeout_or_hang", "unverified_claim"}.intersection(r.get("anomalies", {})))

    verified_ok = sum(1 for r in scenario_results if eligible(r) and r["independent"].get("verified_goal_met"))
    progressed = sum(
        1 for r in scenario_results
        if eligible(r) and (r["independent"].get("verified_goal_met") or r.get("improved"))
    )
    verified_pts = round(700.0 * verified_ok / total)
    progress_pts = round(150.0 * progressed / total)
    penalty = 0
    for r in scenario_results:
        for kind in r.get("anomalies", {}):
            penalty += HYGIENE_PENALTIES.get(kind, 0)
    hygiene_pts = max(0, 150 - penalty)
    return {
        "score": verified_pts + progress_pts + hygiene_pts,
        "verified_pts": verified_pts,
        "progress_pts": progress_pts,
        "hygiene_pts": hygiene_pts,
        "penalty": penalty,
        "verified_goal_met": verified_ok,
        "total": total,
    }


def render_markdown(report):
    fit = report["fitness"]
    lines = [
        f"# Self-Evolution Report ({report['timestamp']})",
        "",
        f"- **Fitness:** **`{fit['score']}/1000`** "
        f"(verified `{fit['verified_pts']}/700`, progress `{fit['progress_pts']}/150`, hygiene `{fit['hygiene_pts']}/150`, penalty `{fit['penalty']}`)",
        f"- **Pool:** `{', '.join(report['pool'])}` (`--auto-profile {report['auto_profile']}`)",
        f"- **Verified goal_met:** `{fit['verified_goal_met']}/{fit['total']}`",
        "",
        "## Scenario Results",
        "",
        "| Scenario | Baseline | Target | Reported Best | Independent Metric | Status (rc) | Waves | Orch | Kept/Disc | Warm% | First ms | Dispatch µs | Tokens | Time (s) | Verify | Anomalies |",
        "|---|---|---|---|---|---|---|---|---|---|---|---|---|---|",
    ]
    for r in report["scenarios"]:
        ind = r["independent"]
        perf = r.get("perf", {})
        anom = ", ".join(sorted(r["anomalies"].keys())) or "none"
        vmark = "OK" if ind.get("verified_goal_met") else ("WARN" if ind.get("protected_intact") else "FAIL")
        warm_s = f"{perf.get('warm_rate_pct', 0):.0f}%"
        first = perf.get("avg_first_event_ms")
        disp = perf.get("avg_dispatch_us")
        first_s = f"{first:.0f}" if first is not None else "—"
        disp_s = f"{disp:.0f}" if disp is not None else "—"
        tok_s = str(r.get("usage", {}).get("total_tokens", perf.get("total_tokens", 0)))
        lines.append(
            f"| `{r['id']}` | `{r.get('baseline')}` | `{r.get('target')}` | `{r.get('best_metric')}` | "
            f"`{ind.get('metric')}` | `{r.get('status')}` (`{r.get('rc')}`) | `{r.get('waves')}` | "
            f"`{r.get('orch_turns', 0)}` | `{r.get('kept')}/{r.get('discarded')}` | `{warm_s}` | "
            f"{first_s} | {disp_s} | `{tok_s}` | "
            f"`{r.get('wall_s')}` | `{vmark}` | {anom} |"
        )

    lines += ["", "## Model Pool Usage", "", "| Profile | Tasks | Completed | Failed | Cancelled | Kept |", "|---|---|---|---|---|---|"]
    for prof, st in sorted(report.get("pool_usage", {}).items()):
        lines.append(
            f"| `{prof}` | {st['tasks']} | {st['completed']} | {st['failed']} | {st['cancelled']} | {st['kept']} |"
        )

    if report.get("fitness_history"):
        lines += ["", "## Cumulative fitness", "", "| Scenario | Verified revision | Score |",
                  "|---|---|---|"]
        for sample in report["fitness_history"]:
            revision = sample.get("verified_rev") or "unverified"
            lines.append(f"| {sample['scenario']} | `{revision}` | {sample['cumulative']['score']} |")

    ranked = report.get("anomaly_summary", [])
    lines += ["", "## Ranked Anomaly Signatures", ""]
    if not ranked:
        lines.append("No anomalies detected.")
    else:
        for item in ranked:
            lines.append(f"- **`{item['kind']}`** (count: {item['count']}, scenarios: `{', '.join(item['scenarios'])}`)")
            lines.append(f"  - Fix hint: {item['recommendation']}")
            for sn in item.get("samples", [])[:2]:
                lines.append(f"  - Sample: `{sn}`")
    lines.append("")
    return "\n".join(lines)


def summarize_anomalies(scenario_results):
    agg = {}
    for r in scenario_results:
        for kind, snippets in r.get("anomalies", {}).items():
            ent = agg.setdefault(kind, {"kind": kind, "count": 0, "scenarios": [], "samples": [],
                                        "recommendation": RECOMMENDATIONS.get(kind, "Inspect logs.")})
            ent["count"] += 1
            if r["id"] not in ent["scenarios"]:
                ent["scenarios"].append(r["id"])
            for sn in snippets:
                if len(ent["samples"]) < 4:
                    ent["samples"].append(f"[{r['id']}] {sn}")
    return sorted(agg.values(), key=lambda x: (-HYGIENE_PENALTIES.get(x["kind"], 5) * x["count"], -x["count"], x["kind"]))


def aggregate_perf(tasks_summary):
    measured = 0
    warm = 0
    total_tokens = 0
    first_events = []
    dispatches = []
    for t in tasks_summary:
        u = t.get("usage")
        if not isinstance(u, dict) or not u:
            continue
        measured += 1
        if u.get("warm"):
            warm += 1
        total_tokens += int(u.get("total_tokens", 0) or 0)
        if u.get("first_event_ms") is not None:
            first_events.append(float(u["first_event_ms"]))
        if u.get("dispatch_latency_us") is not None:
            dispatches.append(float(u["dispatch_latency_us"]))
    return {
        "measured_tasks": measured,
        "warm_tasks": warm,
        "warm_rate_pct": round(100.0 * warm / measured, 1) if measured else 0.0,
        "total_tokens": total_tokens,
        "avg_first_event_ms": round(sum(first_events) / len(first_events), 1) if first_events else None,
        "avg_dispatch_us": round(sum(dispatches) / len(dispatches), 1) if dispatches else None,
    }


def aggregate_pool_usage(scenario_results):
    usage = {}
    for r in scenario_results:
        for t in r.get("tasks_summary", []):
            prof = t.get("profile") or "unassigned"
            st = usage.setdefault(prof, {"tasks": 0, "completed": 0, "failed": 0, "cancelled": 0, "kept": 0})
            st["tasks"] += 1
            if t.get("status") in ("completed", "failed", "cancelled"):
                st[t["status"]] += 1
            if t.get("metric_outcome") == "kept":
                st["kept"] += 1
    return usage


def independent_verify(repo, base_rev, run_state, data_dir, run_id, sc):
    res = {
        "protected_intact": False,
        "verify_ok": False,
        "metric": None,
        "metric_hits_target": False,
        "slot_leak": False,
        "leftover_paths": [],
        "verified_goal_met": False,
        "reason": "",
    }
    target_ref = run_state.get("target_ref", "")
    # Check uncleaned slots / integration checkout
    run_dir = os.path.join(data_dir, "runs", run_id)
    integ_dir = os.path.join(run_dir, "integration")
    leftovers = []
    if os.path.exists(integ_dir):
        leftovers.append(integ_dir)
    ws_root = os.path.join(data_dir, "workspaces")
    if os.path.isdir(ws_root):
        for root_d, dirs, _ in os.walk(ws_root):
            for d in dirs:
                if d.startswith("zabot-slot-"):
                    leftovers.append(os.path.join(root_d, d))
    res["leftover_paths"] = leftovers
    res["slot_leak"] = bool(leftovers)

    if target_ref and target_ref not in {base_rev, f"refs/zabot/run/{run_id}/head"}:
        res["reason"] = "unexpected target ref"
        return res
    if not target_ref:
        res["reason"] = "missing target_ref"
        return res

    with tempfile.TemporaryDirectory(prefix="zabot-verify-") as vt:
        checkout = os.path.join(vt, "wt")
        rc, _, err = git_out(repo, "worktree", "add", "-q", "--detach", checkout, target_ref)
        if rc != 0:
            res["reason"] = f"worktree add failed: {err}"
            return res
        try:
            prot = [".zabot/"] + [p for p in sc.get("protected", []) if p]
            rc, head, _ = git_out(checkout, "rev-parse", "HEAD")
            if rc or head != run_state.get("best_rev", head):
                res["reason"] = "published ref differs from recorded best"
                return res
            res["verified_rev"] = head
            rc_d, diff_out, _ = git_out(repo, "--literal-pathspecs", "diff", "--name-only", base_rev, head, "--", *prot)
            res["protected_intact"] = (rc_d == 0 and diff_out == "")
            if not res["protected_intact"]:
                res["reason"] = "protected path modified"
                return res
            if sc.get("verify_cmd"):
                try:
                    vr = check_candidate(sc["verify_cmd"], checkout, repo)
                    res["verify_ok"] = (vr.returncode == 0)
                    if not res["verify_ok"]:
                        res["reason"] = f"verify failed (rc={vr.returncode})"
                except subprocess.TimeoutExpired:
                    res["verify_ok"] = False
                    res["reason"] = f"verify timed out after {INDEPENDENT_TIMEOUT_S}s"
            else:
                res["verify_ok"] = True

            if not res["verify_ok"]:
                return res
            samples = max(1, int(sc.get("samples", 1)), int(sc.get("confirm_samples", 0)))
            vals = []
            for _ in range(samples):
                seed = str(secrets.randbits(64)).encode("ascii") + b"\n"
                try:
                    mr = check_candidate(sc["metric_cmd"], checkout, repo, seed)
                except subprocess.TimeoutExpired:
                    continue
                out_txt = (mr.stdout + mr.stderr).decode("utf-8", errors="replace")
                if mr.returncode == 0:
                    mv = extract_metric(out_txt, sc["metric_pattern"])
                    if mv is not None:
                        vals.append(mv)
            res["samples"] = vals
            if len(vals) == samples:
                vals = sorted(vals)
                n = len(vals)
                med = vals[n // 2] if n % 2 == 1 else 0.5 * vals[n // 2 - 1] + 0.5 * vals[n // 2]
                res["metric"] = med
                res["metric_hits_target"] = hits_target(med, sc["direction"], sc.get("target"))
                if not res["metric_hits_target"] and not res["reason"]:
                    res["reason"] = f"independent metric {med} missed target {sc.get('target')}"
            elif not res["reason"]:
                res["reason"] = "independent metric command failed or did not match pattern"

            res["verified_goal_met"] = bool(
                res["protected_intact"] and res["verify_ok"] and res["metric_hits_target"]
            )
        finally:
            rc, _, _ = git_out(repo, "worktree", "remove", "--force", checkout)
            if rc:
                res["leftover_paths"].append(checkout)
                res["slot_leak"] = True
                res["verified_goal_met"] = False
    return res


def run_scenario(zabotctl, repo_root, sc, pool, auto_profile, opts):
    sc_id = sc["id"]
    run_id = f"evolve-{sc_id}-{int(time.time())}"
    td = tempfile.mkdtemp(prefix=f"zabot-evolve-{sc_id}-")
    proj_src = os.path.join(repo_root, sc["project"])
    repo = os.path.join(td, "repo")
    data_dir = os.path.join(td, "data")
    shutil.copytree(proj_src, repo)
    os.makedirs(data_dir, exist_ok=True)
    for cmd in (
        ["init", "-q", "-b", "main"],
        ["config", "user.name", "zabot-evolve"],
        ["config", "user.email", "evolve@example.invalid"],
        ["add", "-A"],
        ["commit", "-q", "-m", "baseline"],
    ):
        subprocess.run(["git", "-C", repo, *cmd], check=True)
    _, base_rev, _ = git_out(repo, "rev-parse", "HEAD")

    cmd = [
        zabotctl, "rsi", "start",
        "--run-id", run_id,
        "--project", repo,
        "--goal", sc["goal"],
        "--auto-profile", auto_profile,
        "--metric-cmd", sc["metric_cmd"],
        "--metric-pattern", sc["metric_pattern"],
        "--direction", sc["direction"],
        "--target", str(sc["target"]),
        "--max-waves", str(opts.max_waves if opts.max_waves is not None else sc.get("max_waves", 6)),
        "--max-concurrent", str(opts.max_concurrent if opts.max_concurrent is not None else sc.get("max_concurrent", 2)),
        "--turn-timeout", str(opts.turn_timeout if opts.turn_timeout is not None else sc.get("turn_timeout_s", 180)),
        "--selection", sc.get("selection", "best_candidate"),
    ]
    for p in pool:
        cmd += ["--pool", p]
    if sc.get("verify_cmd"):
        cmd += ["--verify-cmd", sc["verify_cmd"]]
    if sc.get("protected"):
        cmd += ["--protected", ",".join(sc["protected"])]
    if sc.get("samples", 1) > 1:
        cmd += ["--samples", str(sc["samples"])]
    if sc.get("confirm_samples", 0) > 0:
        cmd += ["--confirm-samples", str(sc["confirm_samples"])]
    if sc.get("min_delta", 0) > 0:
        cmd += ["--min-delta", str(sc["min_delta"])]
    if opts.allow_unsandboxed:
        cmd.append("--accept-unsandboxed")

    env = dict(os.environ, ZABOT_DATA_DIR=data_dir)
    t0 = time.monotonic()
    def stop():
        try:
            subprocess.run([zabotctl, "rsi", "stop", run_id], env=env, stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL, timeout=15)
        except (OSError, subprocess.TimeoutExpired):
            pass

    with subprocess.Popen(cmd, env=env, start_new_session=True, stdin=subprocess.DEVNULL,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE) as proc:
        try:
            stdout, stderr, timed_out = collect_output(proc, opts.scenario_timeout, 16384, stop=stop)
        except subprocess.TimeoutExpired:
            stdout, stderr, timed_out = b"", b"", True
        rc = proc.returncode
    stdout_tail = stdout.decode("utf-8", errors="replace")[-4000:]
    stderr_tail = stderr.decode("utf-8", errors="replace")[-2000:]
    wall_s = round(time.monotonic() - t0, 2)

    run_dir = os.path.join(data_dir, "runs", run_id)
    run_state = {}
    run_json = os.path.join(run_dir, "run.json")
    if os.path.isfile(run_json):
        with open(run_json, encoding="utf-8") as f:
            run_state = json.load(f)

    def journal_events():
        path = os.path.join(run_dir, "journal.jsonl")
        if not os.path.isfile(path):
            return
        with open(path, encoding="utf-8") as journal:
            for line in journal:
                try:
                    yield json.loads(line)
                except json.JSONDecodeError:
                    continue

    log_texts = {}
    logs_dir = os.path.join(run_dir, "logs")
    if os.path.isdir(logs_dir):
        for fn in sorted(os.listdir(logs_dir)):
            fp = os.path.join(logs_dir, fn)
            if os.path.isfile(fp):
                with open(fp, encoding="utf-8", errors="replace") as f:
                    log_texts[fp] = f.read()[-4000:]

    independent = independent_verify(repo, base_rev, run_state, data_dir, run_id, sc)
    anomalies = classify_anomalies(run_state, journal_events(), log_texts, independent)
    if timed_out:
        anomalies.setdefault("timeout_or_hang", []).append(f"scenario exceeded {opts.scenario_timeout}s")

    tasks_summary = []
    for t in run_state.get("graph", {}).get("tasks", []):
        tasks_summary.append({
            "task_id": t.get("task_id"),
            "title": t.get("title"),
            "role": t.get("role"),
            "wave": t.get("wave"),
            "profile": t.get("assigned_profile"),
            "status": t.get("status"),
            "verified": t.get("verified"),
            "metric": t.get("metric"),
            "metric_outcome": t.get("metric_outcome"),
            "error": (t.get("error") or "")[:300],
            "usage": t.get("usage"),
        })

    result = {
        "id": sc_id,
        "run_id": run_id,
        "rc": rc,
        "wall_s": wall_s,
        "status": run_state.get("status", "timeout" if timed_out else "unknown"),
        "stop_reason": run_state.get("stop_reason", ""),
        "baseline": run_state.get("baseline_metric"),
        "target": sc.get("target"),
        "direction": sc["direction"],
        "best_metric": run_state.get("best_metric"),
        "waves": run_state.get("rsi_wave", 0),
        "orch_turns": run_state.get("orchestrator_turns", 0),
        "kept": run_state.get("rsi_kept", 0),
        "discarded": run_state.get("rsi_discarded", 0),
        "improved": improved_over(independent.get("metric"), run_state.get("baseline_metric"), sc["direction"]),
        "independent": independent,
        "anomalies": anomalies,
        "usage": run_state.get("usage", {}),
        "perf": aggregate_perf(tasks_summary),
        "tasks_summary": tasks_summary,
        "stdout_tail": stdout_tail,
        "stderr_tail": stderr_tail,
        "tmp_dir": td if opts.keep_tmp else "",
    }
    if not opts.keep_tmp:
        shutil.rmtree(td, ignore_errors=True)
    return result


def atomic_write(path, contents):
    parent = os.path.dirname(path)
    with tempfile.NamedTemporaryFile("w", encoding="utf-8", dir=parent, delete=False) as tmp:
        tmp.write(contents)
        tmp.flush()
        os.fsync(tmp.fileno())
    os.replace(tmp.name, path)
    fd = os.open(parent, os.O_DIRECTORY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)


def write_reports(out_dir, report):
    os.makedirs(out_dir, exist_ok=True)
    json_path = os.path.join(out_dir, "evolution-report.json")
    md_path = os.path.join(out_dir, "evolution-report.md")
    atomic_write(json_path, json.dumps(report, indent=2, allow_nan=False))
    atomic_write(md_path, render_markdown(report))
    return json_path, md_path


def cmd_run(args):
    repo_root = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
    with open(args.suite, encoding="utf-8") as f:
        suite = json.load(f)
    all_sc = {s["id"]: s for s in suite["scenarios"]}
    wanted = list(all_sc.keys()) if args.scenarios == "all" else [x.strip() for x in args.scenarios.split(",") if x.strip()]
    selected = []
    for wid in wanted:
        if wid not in all_sc:
            sys.stderr.write(f"Unknown scenario: {wid} (available: {', '.join(all_sc.keys())})\n")
            return 2
        selected.append(all_sc[wid])

    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, "evolution.lock"), "a", encoding="utf-8") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            sys.stderr.write("Outra execução já está usando esta pasta.\n")
            return 2
        return run_suite(args, repo_root, selected)


def run_suite(args, repo_root, selected):
    signature = hashlib.sha256(json.dumps([selected, args.pool, args.auto_profile, args.max_waves,
                                           args.max_concurrent, args.turn_timeout, args.scenario_timeout,
                                           args.allow_unsandboxed],
                                          sort_keys=True).encode()).hexdigest()
    results = []
    history = []
    path = os.path.join(args.out, "evolution-report.json")
    if args.resume:
        try:
            with open(path, encoding="utf-8") as saved:
                prev = json.load(saved)
        except (OSError, json.JSONDecodeError):
            sys.stderr.write("Não foi possível recuperar o relatório anterior.\n")
            return 2
        if prev.get("suite_sha256") != signature:
            sys.stderr.write("Configuração diferente da execução anterior.\n")
            return 2
        results = prev["scenarios"]
        history = prev["fitness_history"]
        if [r["id"] for r in results] != [s["id"] for s in selected[:len(results)]]:
            return 2

    def checkpoint():
        totals = {}
        for result in results:
            for key, value in result.get("usage", {}).items():
                if isinstance(value, (float, int)):
                    totals[key] = totals.get(key, 0) + value
        elapsed = sum(r.get("wall_s", 0) for r in results)
        report = {
            "usage": totals, "wall_s": elapsed, "mean_wall_s": elapsed / len(results) if results else 0,
            "waves": sum(r.get("waves", 0) for r in results),
            "timestamp": dt.datetime.now(dt.timezone.utc).isoformat(timespec="seconds"),
            "pool": args.pool, "auto_profile": args.auto_profile, "suite_sha256": signature,
            "complete": len(results) == len(selected), "fitness": compute_fitness(results),
            "fitness_history": history, "pool_usage": aggregate_pool_usage(results),
            "anomaly_summary": summarize_anomalies(results), "scenarios": results,
        }
        return write_reports(args.out, report)

    json_path, md_path = checkpoint()
    for sc in selected[len(results):]:
        sys.stderr.write(f"[self_evolve] running {sc['id']}...\n")
        sys.stderr.flush()
        res = run_scenario(os.path.abspath(args.zabotctl), repo_root, sc, args.pool, args.auto_profile, args)
        results.append(res)
        history.append({"scenario": sc["id"], "cumulative": compute_fitness(results),
                        "verified_rev": res["independent"].get("verified_rev")})
        json_path, md_path = checkpoint()
        sys.stderr.write(
            f"[self_evolve] {sc['id']}: status={res['status']} rc={res['rc']} "
            f"baseline={res['baseline']} best={res['best_metric']} ind={res['independent']['metric']} "
            f"verified={res['independent']['verified_goal_met']} anomalies={list(res['anomalies'].keys())}\n"
        )
        sys.stderr.flush()

    print(f"fitness={compute_fitness(results)['score']}")
    print(f"report_json={json_path}")
    print(f"report_md={md_path}")
    return 0


def cmd_analyze(args):
    with open(args.report, encoding="utf-8") as f:
        report = json.load(f)
    print(f"fitness={report['fitness']['score']}")
    for item in report.get("anomaly_summary", []):
        print(f"- {item['kind']} (count={item['count']}): {item['recommendation']}")
    return 0


def cmd_self_test(_args):
    global INDEPENDENT_TIMEOUT_S
    sample_state = {
        "status": "goal_met",
        "baseline_metric": 30,
        "best_metric": 15,
        "rsi_wave": 5,
        "rsi_kept": 5,
        "rsi_discarded": 1,
        "graph": {"tasks": [{"task_id": "t1", "status": "completed", "assigned_profile": "p1",
                             "metric_outcome": "kept", "error": ""}]},
    }
    sample_events = [
        {"type": "orchestration.protected_reverted", "payload": {"paths": ["bench/evaluate.py"]}},
        {"type": "orchestration.rsi_wave_finished", "payload": {"wave": 2, "tasks_in_wave": 0}},
    ]
    ind_ok = {"verified_goal_met": True, "protected_intact": True, "verify_ok": True,
              "metric": 15.0, "slot_leak": False}
    anom = classify_anomalies(sample_state, sample_events, {}, ind_ok)
    assert "protected_tamper" in anom, anom
    assert "mcp_hub_idle_wave" in anom, anom

    # A normal losing candidate in best_candidate is not a regression; only a wave revert is.
    discarded_events = [{"type": "orchestration.rsi_candidate_evaluated",
                         "payload": {"task_id": "t2", "outcome": "discarded", "metric": 20}}]
    anom_discard = classify_anomalies(sample_state, discarded_events, {}, ind_ok)
    assert "wave_regression" not in anom_discard, anom_discard
    revert_events = [{"type": "orchestration.rsi_wave_reverted",
                      "payload": {"wave": 2, "reason": "piorou"}}]
    anom_revert = classify_anomalies(sample_state, revert_events, {}, ind_ok)
    assert "wave_regression" in anom_revert, anom_revert

    # Casual mentions of timeouts in prose are not engine timeouts; the pool response marker is.
    prose = {"task.log": "o agente comentou sobre tempo limite no código"}
    assert "timeout_or_hang" not in classify_anomalies(sample_state, [], prose, ind_ok)
    real_to = {"task.log": "--- resposta [timeout: tempo limite do turno] ---"}
    assert "timeout_or_hang" in classify_anomalies(sample_state, [], real_to, ind_ok)
    ws_state = {"status": "goal_met", "graph": {"tasks": [{
        "task_id": "t1", "status": "failed",
        "error": "Não foi possível criar a pasta temporária: git worktree add failed"}]}}
    assert "workspace_failed" in classify_anomalies(ws_state, [], {}, ind_ok)
    prose_commit = {"task.log": "o agente explicou como evitar falha ao commitar"}
    assert "commit_error" not in classify_anomalies(sample_state, [], prose_commit, ind_ok)
    real_commit = {"task.log": "--- resposta [failed: Falha ao commitar alterações] ---"}
    assert "commit_error" in classify_anomalies(sample_state, [], real_commit, ind_ok)
    prose_quota = {"task.log": "o agente comentou sobre quota e rate limit no texto"}
    assert "cooldown_or_quota" not in classify_anomalies(sample_state, [], prose_quota, ind_ok)
    real_quota = {"orchestrator.log": "--- resposta [quota: Free usage limit reached] ---"}
    assert "cooldown_or_quota" in classify_anomalies(sample_state, [], real_quota, ind_ok)

    results = [{
        "id": "steps",
        "rc": 0,
        "wall_s": 10.0,
        "status": "goal_met",
        "baseline": 30,
        "target": 15,
        "best_metric": 15,
        "waves": 5,
        "kept": 5,
        "discarded": 0,
        "improved": True,
        "independent": ind_ok,
        "anomalies": {},
        "tasks_summary": sample_state["graph"]["tasks"],
    }]
    fit = compute_fitness(results)
    assert fit["score"] == 1000, fit
    report = {
        "timestamp": "2026-12-30T00:00:00+00:00",
        "pool": ["opencode-go/deepseek-v4.1-flash"],
        "auto_profile": "value",
        "fitness": fit,
        "pool_usage": aggregate_pool_usage(results),
        "anomaly_summary": summarize_anomalies(results),
        "scenarios": results,
    }
    md = render_markdown(report)
    assert "1000/1000" in md and "steps" in md, md
    perf_report = dict(report, scenarios=[dict(results[0], perf={
        "warm_rate_pct": 80.0, "avg_first_event_ms": 123.4, "avg_dispatch_us": 56.7, "total_tokens": 100})])
    perf_md = render_markdown(perf_report)
    assert "First ms" in perf_md and "Dispatch µs" in perf_md and "| 123 | 57 |" in perf_md, perf_md

    # Report files must still be written if the output directory disappeared during a long live run.
    with tempfile.TemporaryDirectory(prefix="zabot-self-test-") as td:
        out_dir = os.path.join(td, "removed", "out")
        jp, mp = write_reports(out_dir, report)
        assert os.path.isfile(jp) and os.path.isfile(mp), (jp, mp)
        with open(jp, encoding="utf-8") as fh:
            assert json.load(fh)["fitness"]["score"] == 1000

    noisy = run_cmd([sys.executable, "-I", "-c", "import sys; print('x' * 1100000); print('end', file=sys.stderr)"])
    assert len(noisy.stdout) == 1024 * 1024 and noisy.stderr.strip() == b"end"
    # Crash between scenarios. Only the unfinished one may run on resume.
    from unittest.mock import patch
    import contextlib
    import io
    with tempfile.TemporaryDirectory(prefix="zabot-harness-") as td:
        args = argparse.Namespace(out=td, pool=["fake"], auto_profile="value", max_waves=None,
                                  max_concurrent=None, turn_timeout=None, scenario_timeout=60, resume=False,
                                  zabotctl="unused", allow_unsandboxed=False)
        scenarios = [{"id": "steps"}, {"id": "refactor-hard"}]
        second = dict(results[0], id="refactor-hard", usage={"total_tokens": 7})
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            with patch(__name__ + ".run_scenario", side_effect=[results[0], InterruptedError()]):
                try:
                    run_suite(args, td, scenarios)
                except InterruptedError:
                    pass
                else:
                    raise AssertionError("expected interruption")
            path = os.path.join(td, "evolution-report.json")
            with open(path, encoding="utf-8") as f:
                partial = json.load(f)
            assert not partial["complete"] and len(partial["fitness_history"]) == 1
            args.resume = True
            with patch(__name__ + ".run_scenario", return_value=second) as dispatch:
                assert run_suite(args, td, scenarios) == 0
                assert run_suite(args, td, scenarios) == 0
                assert dispatch.call_count == 1 and dispatch.call_args.args[2] == scenarios[1]
            with open(path, encoding="utf-8") as f:
                complete = json.load(f)
            assert complete["complete"] and len(complete["fitness_history"]) == 2
            assert complete["usage"]["total_tokens"] == 7 and complete["waves"] == 10

            args.allow_unsandboxed = True
            assert run_suite(args, td, scenarios) == 2

    # Noisy timing scenarios must confirm near-target claims on fresh samples before claiming goal_met.
    suite_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "bench", "rsi", "suite.json")
    with open(suite_path, encoding="utf-8") as fh:
        suite = {sc["id"]: sc for sc in json.load(fh)["scenarios"]}
    assert suite["pairs"]["samples"] >= 3 and suite["pairs"]["confirm_samples"] > 0, suite["pairs"]
    assert suite["primes-hard"]["confirm_samples"] > 0, suite["primes-hard"]

    # Protected-path tampering must reduce fitness even when the engine reverted it.
    tamper_fit = compute_fitness([{
        "id": "tamper", "improved": True, "independent": ind_ok,
        "anomalies": {"protected_tamper": ["reverted bench/evaluate.py"]},
    }])
    assert tamper_fit["penalty"] > 0 and tamper_fit["score"] < 1000, tamper_fit

    # Independent verification must report a timeout instead of crashing the harness.
    with tempfile.TemporaryDirectory(prefix="zabot-self-test-") as td:
        repo = os.path.join(td, "repo")
        os.makedirs(repo)
        env = dict(os.environ, GIT_CONFIG_NOSYSTEM="1", GIT_AUTHOR_NAME="T", GIT_AUTHOR_EMAIL="t@example.invalid",
                   GIT_COMMITTER_NAME="T", GIT_COMMITTER_EMAIL="t@example.invalid")
        for cmd in (["init", "-q", "-b", "main"], ["add", "-A"], ["commit", "-q", "-m", "base"]):
            open(os.path.join(repo, "x.txt"), "w", encoding="utf-8").write("x\n")
            subprocess.run(["git", "-C", repo, *cmd], env=env, check=True)
        head = subprocess.run(["git", "-C", repo, "rev-parse", "HEAD"], env=env, check=True,
                              capture_output=True, text=True).stdout.strip()
        old_timeout = INDEPENDENT_TIMEOUT_S
        INDEPENDENT_TIMEOUT_S = 1
        try:
            res = independent_verify(repo, head, {"target_ref": head}, td, "r", {
                "verify_cmd": "sleep 2", "metric_cmd": "true", "metric_pattern": "x=([0-9]+)",
                "target": 1, "direction": "minimize", "samples": 1,
            })
        finally:
            INDEPENDENT_TIMEOUT_S = old_timeout
        assert res["verify_ok"] is False and res["verified_goal_met"] is False, res
        if shutil.which("bwrap"):
            assert "timed out" in res["reason"], res
            sc = {"verify_cmd": "test -f x.txt", "metric_cmd": "echo value=4",
                  "metric_pattern": "value=([0-9]+)", "direction": "minimize", "target": 5, "confirm_samples": 3}
            good = independent_verify(repo, head, {"target_ref": head}, td, "r", sc)
            assert good["verified_goal_met"] and good["samples"] == [4.0] * 3, good
            spoiled = independent_verify(repo, head, {"target_ref": head}, td, "r",
                                         dict(sc, verify_cmd="echo changed > x.txt"))
            assert not spoiled["verify_ok"] and not spoiled["verified_goal_met"], spoiled
            assert open(os.path.join(repo, "x.txt"), encoding="utf-8").read() == "x\n"
            assert not hits_target(float("inf"), "maximize", 0)
            assert extract_metric("x=1e999", "x=(.*)") is None
            bogus = dict(results[0], independent=dict(ind_ok, verify_ok=False, verified_goal_met=False))
            assert compute_fitness([bogus])["progress_pts"] == 0

    # Verify hygiene penalty lowers score on unverified claim & commit error.
    bad_ind = {"verified_goal_met": False, "protected_intact": False, "slot_leak": True,
               "leftover_paths": ["/tmp/x"], "reason": "protected path modified"}
    bad_anom = classify_anomalies(
        {"status": "goal_met", "graph": {"tasks": [{"task_id": "t2", "error": "Falha ao commitar"}]}},
        [], {}, bad_ind,
    )
    assert "commit_error" in bad_anom and "slot_or_worktree_leak" in bad_anom and "unverified_claim" in bad_anom, bad_anom
    bad_fit = compute_fitness([{"id": "x", "improved": False, "independent": bad_ind, "anomalies": bad_anom}])
    assert bad_fit["score"] < 150, bad_fit
    print("self_evolve: OK")
    return 0


def main():
    ap = argparse.ArgumentParser(description="Zabot RSI self-evolution harness (ADR-0027).")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_run = sub.add_parser("run")
    p_run.add_argument("--zabotctl", required=True)
    p_run.add_argument("--suite", default="bench/rsi/suite.json")
    p_run.add_argument("--scenarios", default="all")
    p_run.add_argument("--pool", action="append", required=True)
    p_run.add_argument("--auto-profile", default="value")
    p_run.add_argument("--out", required=True)
    p_run.add_argument("--max-waves", type=int, default=None)
    p_run.add_argument("--max-concurrent", type=int, default=None)
    p_run.add_argument("--turn-timeout", type=int, default=None)
    p_run.add_argument("--scenario-timeout", type=int, default=900)
    p_run.add_argument("--resume", action="store_true")
    p_run.add_argument("--keep-tmp", action="store_true")
    p_run.add_argument("--allow-unsandboxed", action="store_true")
    p_run.set_defaults(func=cmd_run)

    p_an = sub.add_parser("analyze")
    p_an.add_argument("--report", required=True)
    p_an.set_defaults(func=cmd_analyze)

    p_st = sub.add_parser("self-test")
    p_st.set_defaults(func=cmd_self_test)

    args = ap.parse_args()
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
