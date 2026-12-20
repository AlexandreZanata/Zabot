#!/usr/bin/env python3
"""Aggregate run_bench.py results, filter local data and render Markdown tables.

    python3 -I bench/goals/report.py --input /tmp/bench/r0 --input /tmp/bench/r1 \\
        --export docs/benchmarks/2026-12-18-opencode-go

Filtering: absolute machine paths (home, temporary directories) become placeholders, and nothing but metrics,
failure reasons and short error messages is exported (no prompts, no agent answers).
"""

import argparse
import json
import os
import re
import statistics
import sys

HOME = os.path.expanduser("~")
USER = os.path.basename(HOME)
HERE = os.path.dirname(os.path.abspath(__file__))


def redact(v):
    if isinstance(v, str):
        s = re.sub(r"/tmp/[^\s\"']*?/(w|work|bench|scratchpad)/[^\s\"']*", "<work>", v)
        s = s.replace(HOME, "~")
        if USER and len(USER) >= 3:
            s = re.sub(rf"\b{re.escape(USER)}\b", "<user>", s)
        s = re.sub(r"(sk|ghp|gho|xox[abp])[-_][A-Za-z0-9_-]{8,}", "<secret>", s)
        return s
    if isinstance(v, list):
        return [redact(x) for x in v]
    if isinstance(v, dict):
        return {k: redact(x) for k, x in v.items()}
    return v


def read(inputs, name):
    out = []
    for e in inputs:
        p = os.path.join(e, name)
        if os.path.exists(p):
            with open(p, encoding="utf-8") as f:
                out += [json.loads(line) for line in f if line.strip()]
    return out


def fmt(v, digits=1):
    if v is None:
        return "—"
    if isinstance(v, bool):
        return "yes" if v else "no"
    if isinstance(v, float):
        return f"{v:,.{digits}f}"
    if isinstance(v, int):
        return f"{v:,}"
    return str(v)


def fmt_metric(v):
    """A metric value: ratios and scores keep 3 decimals (0.877 vs a 0.86 target), large values use fmt."""
    if isinstance(v, float) and abs(v) < 100:
        return f"{v:.3f}".rstrip("0").rstrip(".")
    return fmt(v)


def pct(xs, q):
    xs = sorted(x for x in xs if x is not None)
    if not xs:
        return None
    return xs[min(len(xs) - 1, int(round(q * (len(xs) - 1))))]


def table(header, rows):
    out = ["| " + " | ".join(header) + " |", "|" + "|".join("---" for _ in header) + "|"]
    out += ["| " + " | ".join(str(c) for c in r) + " |" for r in rows]
    return "\n".join(out)


def sort_key(r):
    return (r["scenario"], r.get("metric_rev", ""), r["instructions"], r.get("engine") or "", r["structure"],
            r.get("at", ""))


def section_runs(runs):
    rows = []
    for r in sorted(runs, key=sort_key):
        rows.append([scenario_label(r, runs), r["structure"], r["instructions"], r.get("engine") or "—",
                     r["status"], fmt(r["goal_met"]),
                     fmt(r["time_to_goal_s"]), fmt(r["iterations"]), f"{fmt_metric(r['best'])} / {fmt_metric(r['target'])}",
                     f"{r['turns_ok']}/{r['turns']}", fmt(r["turn_p50_s"]), fmt(r["turn_p90_s"]),
                     fmt(r["tokens_in"]), fmt(r["tokens_out"]), r["protected_reverted"], r["verify_rejections"],
                     fmt(r["wall_s"]), fmt(r.get("host_load_avg"))])
    return table(["scenario", "structure", "instr.", "engine", "status", "goal", "s to goal", "iterations", "best / target",
                  "turns ok", "turn p50 s", "turn p90 s", "tokens in", "tokens out", "protected reverted",
                  "verify rejections", "wall s", "host load avg"], rows)


def section_models(turns, runs, profiles):
    by = {}
    for t in turns:
        by.setdefault(t["profile"], []).append(t)
    wins = {}
    for r in runs:
        for a, n in r.get("wins_by_profile", {}).items():
            wins[a] = wins.get(a, 0) + n
    rows = []
    for profile, ts in sorted(by.items()):
        ok = [t for t in ts if t["result"] == "ok"]
        failures = {}
        for t in ts:
            if t["result"] != "ok":
                failures[t["result"]] = failures.get(t["result"], 0) + 1
        n = len(ts)
        # A turn cancelled because the owner stopped the run is not the agent's failure.
        counted = n - failures.get("cancelled", 0)
        info = profiles.get(profile) or profiles.get(profile.rsplit("-", 1)[0], {})  # "ds-high" → "ds"
        rows.append([profile, info.get("name", ""), info.get("tier", ""), n,
                     f"{100 * (counted - len(ok)) / counted:.0f}%" if counted else "—",
                     ", ".join(f"{k} {v}" for k, v in sorted(failures.items())) or "—",
                     fmt(pct([t.get("duration_ms", 0) / 1000 for t in ok], 0.5)),
                     fmt(pct([t.get("duration_ms", 0) / 1000 for t in ok], 0.9)),
                     fmt(pct([t["first_event_ms"] / 1000 for t in ok if t.get("first_event_ms") is not None], 0.5)),
                     fmt(int(statistics.mean([t.get("input_tokens", 0) for t in ok]))) if ok else "—",
                     fmt(int(statistics.mean([t.get("output_tokens", 0) for t in ok]))) if ok else "—",
                     fmt(int(statistics.mean([t.get("cached_read_tokens", 0) for t in ok]))) if ok else "—",
                     fmt(statistics.mean([t.get("tool_calls", 0) for t in ok])) if ok else "—",
                     wins.get(profile, 0)])
    return table(["profile", "model", "tier", "turns", "failure rate", "failures by kind", "turn p50 s", "turn p90 s",
                  "1st event p50 s", "tokens in/turn", "tokens out/turn", "cache read/turn", "tool calls/turn",
                  "improvements kept"], rows)


def section_scenarios(runs):
    by = {}
    for r in runs:
        by.setdefault(scenario_label(r, runs), []).append(r)
    rows = []
    for s, rs in sorted(by.items()):
        met = [r for r in rs if r["goal_met"]]
        rows.append([s, len(rs), f"{len(met)}/{len(rs)}",
                     fmt(pct([r["time_to_goal_s"] for r in met], 0.5)),
                     fmt(pct([r["iterations"] for r in rs], 0.5)),
                     ", ".join(sorted({r["structure"] for r in met})) or "—",
                     sum(r["verify_rejections"] for r in rs), sum(r["protected_reverted"] for r in rs),
                     sum(r["no_changes"] for r in rs)])
    return table(["scenario", "runs", "goal met", "s to goal (median)", "iterations (median)", "structures that met it",
                  "verify rejections", "protected reverted", "no changes"], rows)


def scenario_label(r, runs):
    """Scenario name, plus the measurement revision when the scenario was measured in more than one way."""
    revs = {x.get("metric_rev", "") for x in runs if x["scenario"] == r["scenario"]}
    return r["scenario"] + (f" [{r.get('metric_rev', '')}]" if len(revs) > 1 else "")


def section_rounds(runs):
    groups = {}
    for r in runs:
        variant = (r["instructions"], r.get("engine") or "—")
        groups.setdefault((scenario_label(r, runs), r["structure"]), {}).setdefault(variant, []).append(r)
    rows = []
    for (c, e), per_v in sorted(groups.items()):
        if len(per_v) < 2:
            continue
        for (v, eng), rs in sorted(per_v.items()):
            met = sum(1 for r in rs if r["goal_met"])
            rows.append([c, e, v, eng, f"{met}/{len(rs)}",
                         fmt(pct([r["time_to_goal_s"] for r in rs], 0.5)),
                         fmt(pct([r["iterations"] for r in rs], 0.5)),
                         fmt_metric(pct([r["best"] for r in rs], 0.5)),
                         fmt(int(statistics.mean([r["tokens_in"] + r["tokens_out"] for r in rs]))),
                         sum(r["protected_reverted"] for r in rs), sum(r["verify_rejections"] for r in rs),
                         sum(r["no_changes"] for r in rs)])
    if not rows:
        return "_No scenario/structure pair has two instruction or engine versions yet._"
    return table(["scenario", "structure", "instr.", "engine", "goal met", "s to goal (median)", "iterations (median)",
                  "best (median)", "tokens/run", "protected reverted", "verify rejections", "no changes"], rows)


def notes(r, manual):
    """What could be improved in this run, derived from its metrics (plus manual notes, if any)."""
    n = []
    it = r.get("iterations") or 0
    if r["goal_met"]:
        if (r.get("goal_iteration") or 0) <= 1:
            n.append("Goal met in the 1st iteration: the scenario does not separate models; a harder target would.")
    elif r["status"] == "limit_reached":
        n.append(f"Goal not met in {it} iterations (best {fmt_metric(r['best'])}, target {fmt_metric(r['target'])}): give approach "
                 "hints in the instructions, use a graph with research/review, or allow more iterations.")
    elif r["status"] == "setup_failed":
        n.append(f"Setup failed ({r.get('stop_reason') or 'no reason'}): the run never reached the agents.")
    elif r["status"] == "stopped" and not r.get("stops"):
        n.append(f"Stopped without a scheduled stop ({r.get('stop_reason') or 'no reason'}).")
    if r["verify_rejections"]:
        n.append(f"{r['verify_rejections']} candidate(s) improved the metric but failed verification: state the rule "
                 "in the instructions and ask the agent to run the checks before finishing.")
    if r["no_changes"]:
        n.append(f"{r['no_changes']} experiment(s) changed nothing: the agent only answered, or tried an idea and "
                 "restored the code itself; read its summary, and instruct it to leave its best change in the files.")
    if r["protected_reverted"]:
        n.append(f"Touched protected paths {r['protected_reverted']} time(s) (reverted by the engine): the "
                 "instructions should list what must not change.")
    if r.get("protected_reverted_in_measurement"):
        n.append(f"The candidate's code changed protected files while it was measured "
                 f"{r['protected_reverted_in_measurement']} time(s) (restored before the next run): read best.diff "
                 "for metric gaming.")
    if r["metric_failures"]:
        n.append(f"{r['metric_failures']} candidate(s) broke the measurement (error, timeout or format): ask for a "
                 "quick local run before finishing.")
    discarded = r.get("discarded") or 0
    if it >= 3 and discarded >= 2 * max(1, r.get("kept") or 0):
        n.append(f"Many discards ({discarded} vs {r.get('kept') or 0} kept): weak hypotheses; use a structure with a "
                 "research step or a monitor, and make the history more visible.")
    if (r.get("turn_p90_s") or 0) > 180:
        n.append(f"Slow turns (p90 {fmt(r['turn_p90_s'])} s): narrow the scope per node or split into more nodes.")
    tok = (r.get("tokens_in") or 0) + (r.get("tokens_out") or 0)
    if it and tok / max(1, it) > 400_000:
        n.append(f"High token use ({fmt(int(tok / it))} per iteration): lower session_max_turns or the history sent.")
    f = r.get("failures_by_kind") or {}
    if f.get("quota"):
        n.append(f"{f['quota']} turn(s) out of quota: rotation/failover covered them; keep fallback profiles.")
    if f.get("cancelled") and not r.get("stops"):
        if r["status"] == "limit_reached":
            n.append(f"{f['cancelled']} turn(s) still running were cancelled when the run hit its time limit.")
        else:
            n.append(f"{f['cancelled']} turn(s) cancelled without an owner stop: check the engine log.")
    if f.get("timeout"):
        n.append(f"{f['timeout']} turn(s) timed out: raise turn_timeout_s or split the task.")
    if f.get("failed") or f.get("exited"):
        errors = "; ".join(sorted(set(e[:90] for e in r.get("agent_errors", []))))[:240]
        n.append(f"{(f.get('failed') or 0) + (f.get('exited') or 0)} turn(s) failed ({errors}).")
    vr = r.get("verify_repairs") or {}
    if vr.get("requested"):
        n.append(f"{vr['requested']} repair turn(s) after a failed verification; {vr.get('kept', 0)} repaired "
                 "candidate(s) kept.")
    if r.get("salvaged"):
        n.append(f"{r['salvaged']} timed-out turn(s) had their partial work measured instead of discarded.")
    if r.get("stalled_alerts"):
        n.append(f"The engine raised {r['stalled_alerts']} stall alert(s): read the agents' summaries; they may say "
                 "the goal cannot be met as specified.")
    if r.get("procs_left"):
        n.append(f"{r['procs_left']} process(es) left after the end: possible leak.")
    for s in r.get("stops", []):
        if s["seconds_to_exit"] > 45:
            n.append(f"Stop took {s['seconds_to_exit']} s (target: 45 s at most).")
    n += manual.get(r["run"], [])
    if not n:
        n.append("No problems detected; next step is measuring variance with repetitions.")
    return n


def section_notes(runs, manual):
    out = []
    for r in sorted(runs, key=sort_key):
        out.append(f"- **{scenario_label(r, runs)} · {r['structure']} · {r['instructions']} · engine "
                   f"{r.get('engine') or '—'} · `{r['run'][-6:]}`** ({r['status']}, {fmt(r['wall_s'])} s): "
                   + " ".join(notes(r, manual)))
    return "\n".join(out)


def section_resilience(runs):
    rows = []
    for r in runs:
        if not r.get("stops") and r["structure"] not in ("failover", "free-fallback") and r["procs_left"] == 0:
            continue
        stops = "; ".join(f"{x['mode']}: exited in {x['seconds_to_exit']} s (code {x['exit_code']})" for x in r.get("stops", []))
        rows.append([r["scenario"], r["structure"], r["status"], stops or "—",
                     ", ".join(f"{k} {v}" for k, v in r["failures_by_kind"].items()) or "—",
                     r["procs_left"], fmt(r["rss_max_mb"]), r["procs_max"]])
    if not rows:
        return "_No resilience runs._"
    return table(["scenario", "structure", "status", "stops", "turn failures", "processes left",
                  "zabotctl max RSS MB", "max child processes"], rows)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--input", action="append", required=True)
    ap.add_argument("--export", default="")
    ap.add_argument("--notes", default="", help="JSON {run_id: [note, ...]} with manual observations")
    a = ap.parse_args()
    runs = read(a.input, "runs.jsonl")
    turns = read(a.input, "turns.jsonl")
    with open(os.path.join(HERE, "profiles.json"), encoding="utf-8") as f:
        profiles = json.load(f)
    manual = {}
    if a.notes and os.path.exists(a.notes):
        with open(a.notes, encoding="utf-8") as f:
            manual = json.load(f)
    md = [f"Total: {len(runs)} runs, {len(turns)} agent turns.", "",
          "## Per scenario", "", section_scenarios(runs), "",
          "## Per model (all turns)", "", section_models(turns, runs, profiles), "",
          "## All runs", "", section_runs(runs), "",
          "## Teaching rounds (same scenario and structure, different instructions or engine)", "", section_rounds(runs), "",
          "## Resilience and resources", "", section_resilience(runs), "",
          "## What to improve in each run", "", section_notes(runs, manual), ""]
    for r in runs:
        r["improvements"] = notes(r, manual)
    text = "\n".join(md)
    if a.export:
        os.makedirs(a.export, exist_ok=True)
        with open(os.path.join(a.export, "runs.jsonl"), "w", encoding="utf-8") as f:
            for r in sorted(runs, key=sort_key):
                f.write(json.dumps(redact(r), ensure_ascii=False) + "\n")
        fields = ("run", "scenario", "structure", "instructions", "iteration", "lane", "node", "profile", "model", "result",
                  "duration_ms", "first_event_ms", "first_text_ms", "tool_calls", "input_tokens", "output_tokens",
                  "thought_tokens", "cached_read_tokens", "total_tokens", "fresh_session", "at_s", "error")
        with open(os.path.join(a.export, "turns.jsonl"), "w", encoding="utf-8") as f:
            for t in turns:
                f.write(json.dumps(redact({k: t[k] for k in fields if k in t}), ensure_ascii=False) + "\n")
        with open(os.path.join(a.export, "tables.md"), "w", encoding="utf-8") as f:
            f.write(redact(text))
    print(redact(text))
    return 0


if __name__ == "__main__":
    sys.exit(main())
