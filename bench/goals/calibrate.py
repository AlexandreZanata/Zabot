#!/usr/bin/env python3
"""Measure reference solutions with a scenario's own metric, to calibrate its targets (no agents involved).

    python3 -I bench/goals/calibrate.py --scenario pairs --reps 10 bench/goals/scenarios/pairs/calibration/*.py

Each solution replaces the scenario's solution file (--as, default: the only top-level .py file of project/) in its
own fresh copy of project/. The verification (goal.verify) runs once per solution; then the metric (goal.metric)
runs --reps times per solution, interleaved across the solutions so that the load of a shared host hits them alike.
Prints every value with the 1-minute host load, then min, 10th percentile and median per solution.
"""

import argparse
import json
import os
import re
import shutil
import statistics
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SCENARIOS = os.path.join(HERE, "scenarios")


def load():
    with open("/proc/loadavg", encoding="utf-8") as f:
        return float(f.read().split()[0])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--scenario", required=True)
    ap.add_argument("--as", dest="target", default="", help="solution file inside project/ (e.g. pairs.py)")
    ap.add_argument("--reps", type=int, default=5)
    ap.add_argument("solutions", nargs="+")
    a = ap.parse_args()
    project = os.path.join(SCENARIOS, a.scenario, "project")
    with open(os.path.join(SCENARIOS, a.scenario, "scenario.json"), encoding="utf-8") as f:
        scen = json.load(f)
    goal = scen["goal"]
    hard = scen.get("hard", {}).get("metric", {}).get("target")
    target = a.target or next(n for n in sorted(os.listdir(project)) if n.endswith(".py"))
    pattern = re.compile(goal["metric"]["pattern"], re.MULTILINE)
    work = tempfile.mkdtemp(prefix="zabot-calibrate-")
    copies = {}
    try:
        for sol in a.solutions:
            name = os.path.splitext(os.path.basename(sol))[0]
            copies[name] = os.path.join(work, name)
            shutil.copytree(project, copies[name], ignore=shutil.ignore_patterns("__pycache__"))
            shutil.copy(sol, os.path.join(copies[name], target))
            v = subprocess.run(goal["verify"]["command"], shell=True, cwd=copies[name], capture_output=True, text=True,
                               timeout=goal["verify"].get("timeout_s", 300))
            if v.returncode != 0:
                print(f"{name}: verification failed\n{(v.stdout + v.stderr)[-1500:]}", flush=True)
                return 1
        values = {name: [] for name in copies}
        for rep in range(1, a.reps + 1):
            for name, cwd in copies.items():
                before = load()
                m = subprocess.run(goal["metric"]["command"], shell=True, cwd=cwd, capture_output=True, text=True,
                                   timeout=goal["metric"].get("timeout_s", 600))
                found = pattern.search(m.stdout)
                if not found:
                    print(f"{name} r{rep}: no value in the metric output\n{(m.stdout + m.stderr)[-800:]}", flush=True)
                    continue
                values[name].append(float(found.group(1)))
                print(f"{name} r{rep}: {found.group(1)} (load {before})", flush=True)
        print(f"\n{a.scenario}: min / p10 / median over {a.reps} runs (target {goal['metric'].get('target')}"
              + (f", hard {hard})" if hard is not None else ")"))
        for name, vs in values.items():
            if vs:
                vs.sort()
                print(f"  {name}: {vs[0]} / {vs[len(vs) // 10]} / {statistics.median(vs):.3f}")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
