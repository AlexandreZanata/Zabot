#!/usr/bin/env python3
"""3-tier Auto-router calibration benchmark suite (ADR-0018, ADR-0020).

Runs three progressively harder Python tasks (easy bug, concurrency/algorithm,
multi-file refactor) across an allowed (agent, model, effort) matrix inside
bwrap sandbox using temporary ZABOT_DATA_DIR (INV-15). Outputs a JSONL journal
compatible with `zabotctl auto calibrate` plus a Markdown summary report.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

TIERS = {
    "tier1_easy_bug": {
        "role": "repair",
        "files": {
            "range_merge.py": (
                "def merge_ranges(ranges):\n"
                "    if not ranges:\n"
                "        return []\n"
                "    pts = sorted(ranges)\n"
                "    out = [list(pts[0])]\n"
                "    for s, e in pts[1:]:\n"
                "        if s < out[-1][1]:  # BUG: adjacent ranges should merge\n"
                "            out[-1][1] = max(out[-1][1], e)\n"
                "        else:\n"
                "            out.append([s, e])\n"
                "    return [tuple(x) for x in out]\n"
            ),
            "test_task.py": (
                "import unittest\n"
                "from range_merge import merge_ranges\n"
                "class T(unittest.TestCase):\n"
                "    def test_empty(self): self.assertEqual(merge_ranges([]), [])\n"
                "    def test_adjacent(self): self.assertEqual(merge_ranges([(1,2),(2,3)]), [(1,3)])\n"
                "    def test_overlap(self): self.assertEqual(merge_ranges([(5,7),(1,4),(3,6)]), [(1,7)])\n"
                "    def test_disjoint(self): self.assertEqual(merge_ranges([(1,2),(4,5)]), [(1,2),(4,5)])\n"
                "if __name__ == '__main__': unittest.main()\n"
            ),
        },
        "goal": "Fix merge_ranges in range_merge.py so adjacent and overlapping ranges merge properly and `python3 -m unittest test_task.py` passes.",
        "verify": "python3 -m unittest test_task.py",
    },
    "tier2_algo_concurrency": {
        "role": "algorithm",
        "files": {
            "lru_ttl.py": (
                "# Implement ThreadSafeLruTtl(capacity: int, clock=time.monotonic)\n"
                "# Methods: set(key, value, ttl_s=None), get(key, default=None), __len__()\n"
                "import time\n"
                "class ThreadSafeLruTtl:\n"
                "    def __init__(self, capacity, clock=time.monotonic):\n"
                "        raise NotImplementedError\n"
            ),
            "test_task.py": (
                "import threading, unittest\n"
                "from lru_ttl import ThreadSafeLruTtl\n"
                "class FakeClock:\n"
                "    def __init__(self): self.t = 0.0\n"
                "    def __call__(self): return self.t\n"
                "class T(unittest.TestCase):\n"
                "    def test_lru_eviction(self):\n"
                "        c = ThreadSafeLruTtl(2, clock=FakeClock())\n"
                "        c.set('a', 1); c.set('b', 2); self.assertEqual(c.get('a'), 1)\n"
                "        c.set('c', 3); self.assertIsNone(c.get('b')); self.assertEqual(c.get('a'), 1)\n"
                "    def test_ttl(self):\n"
                "        clk = FakeClock(); c = ThreadSafeLruTtl(3, clock=clk)\n"
                "        c.set('x', 42, ttl_s=5.0); clk.t = 4.9; self.assertEqual(c.get('x'), 42)\n"
                "        clk.t = 5.0; self.assertIsNone(c.get('x')); self.assertEqual(len(c), 0)\n"
                "    def test_threads(self):\n"
                "        c = ThreadSafeLruTtl(32)\n"
                "        def work(tid):\n"
                "            for i in range(100): c.set((tid, i % 10), i); c.get((tid, i % 10))\n"
                "        ts = [threading.Thread(target=work, args=(k,)) for k in range(6)]\n"
                "        for t in ts: t.start()\n"
                "        for t in ts: t.join()\n"
                "        self.assertLessEqual(len(c), 32)\n"
                "if __name__ == '__main__': unittest.main()\n"
            ),
        },
        "goal": "Implement ThreadSafeLruTtl in lru_ttl.py (LRU eviction, optional TTL expiry using clock, thread-safe with Lock, __len__ excludes expired entries) so `python3 -m unittest test_task.py` passes.",
        "verify": "python3 -m unittest test_task.py",
    },
    "tier3_multifile_refactor": {
        "role": "implement",
        "files": {
            "models.py": (
                "from dataclasses import dataclass\n"
                "@dataclass\n"
                "class OrderItem:\n"
                "    sku: str\n"
                "    qty: int\n"
                "    unit_price_cents: int\n"
            ),
            "pricing.py": (
                "def subtotal(items):\n"
                "    return sum(i.qty * i.unit_price_cents for i in items)\n"
                "def apply_discount(cents, pct):\n"
                "    return int(round(cents * (1.0 - pct / 100.0)))\n"
            ),
            "invoice.py": (
                "from pricing import subtotal, apply_discount\n"
                "def build_invoice(items, discount_pct=0.0, tax_pct=0.0):\n"
                "    sub = subtotal(items)\n"
                "    disc = apply_discount(sub, discount_pct)\n"
                "    # Missing tax computation, negative qty guard, and structured breakdown\n"
                "    return {'subtotal_cents': sub, 'discount_total_cents': disc}\n"
            ),
            "test_task.py": (
                "import unittest\n"
                "from models import OrderItem\n"
                "from pricing import subtotal, apply_discount\n"
                "from invoice import build_invoice\n"
                "class T(unittest.TestCase):\n"
                "    def test_valid(self):\n"
                "        inv = build_invoice([OrderItem('A', 2, 1000), OrderItem('B', 1, 500)], discount_pct=10.0, tax_pct=8.0)\n"
                "        self.assertEqual(inv['subtotal_cents'], 2500)\n"
                "        self.assertEqual(inv['after_discount_cents'], 2250)\n"
                "        self.assertEqual(inv['tax_cents'], 180)\n"
                "        self.assertEqual(inv['total_cents'], 2430)\n"
                "    def test_invalid_qty(self):\n"
                "        with self.assertRaises(ValueError): build_invoice([OrderItem('A', -1, 100)])\n"
                "    def test_invalid_pct(self):\n"
                "        with self.assertRaises(ValueError): apply_discount(100, 120)\n"
                "        with self.assertRaises(ValueError): build_invoice([OrderItem('A', 1, 100)], tax_pct=-5)\n"
                "if __name__ == '__main__': unittest.main()\n"
            ),
        },
        "goal": (
            "Refactor models.py, pricing.py, and invoice.py cleanly: reject negative qty/price and out-of-range pct (0..100) "
            "with ValueError, add apply_tax(cents, tax_pct) in pricing.py, and return subtotal_cents, after_discount_cents, "
            "tax_cents, total_cents in build_invoice so `python3 -m unittest test_task.py` passes."
        ),
        "verify": "python3 -m unittest test_task.py",
    },
}


def init_repo(tier: dict, dest: Path) -> None:
    dest.mkdir(parents=True, exist_ok=True)
    for name, content in tier["files"].items():
        (dest / name).write_text(content, encoding="utf-8")
    subprocess.run(["git", "init", "-q"], cwd=dest, check=True)
    subprocess.run(["git", "config", "user.email", "bench@zabot.invalid"], cwd=dest, check=True)
    subprocess.run(["git", "config", "user.name", "Zabot Bench"], cwd=dest, check=True)
    subprocess.run(["git", "add", "."], cwd=dest, check=True)
    subprocess.run(["git", "commit", "-q", "-m", "init"], cwd=dest, check=True)


def run_case(zabotctl: str, tier_name: str, agent: str, model: str, effort: str,
             cmd: str, args_list: list[str], timeout_s: int, out_journal: Path) -> dict:
    tier = TIERS[tier_name]
    short_tag = tier_name.split("_", 1)[0]  # Keep hub.sock path well under UNIX sun_path (108 bytes).
    with tempfile.TemporaryDirectory(prefix="zc-") as tmp:
        tmp_path = Path(tmp)
        repo = tmp_path / "r"
        data_dir = tmp_path / "d"
        data_dir.mkdir()
        init_repo(tier, repo)

        prof_id = f"{agent}-{model.replace('/', '_')}-{effort}"
        cfg = {
            "name": short_tag,
            "project": str(repo),
            "goal": tier["goal"],
            "verify": {"command": tier["verify"], "timeout_s": 60, "retries": 0},
            "limits": {"max_concurrent": 1, "max_tasks": 2, "max_orchestrator_turns": 2, "turn_timeout_s": timeout_s},
            "auto": {"enabled": False},
            "sandbox": {"mode": "auto", "hide_home": True, "agent_network": True, "command_network": False},
            "agents": {
                prof_id: {
                    "agent": agent,
                    "command": cmd,
                    "args": args_list,
                    "model": model,
                    "effort": "" if effort == "default" else effort,
                }
            },
            "roles": {
                "orchestrator": {"agents": [prof_id], "strategy": "failover"},
                tier["role"]: {"agents": [prof_id], "strategy": "failover"},
                "implement": {"agents": [prof_id], "strategy": "failover"},
            },
        }
        cfg_path = tmp_path / "orch.json"
        cfg_path.write_text(json.dumps(cfg, indent=2), encoding="utf-8")

        env = dict(os.environ)
        env["ZABOT_DATA_DIR"] = str(data_dir)
        t0 = time.monotonic()
        out_text = ""
        try:
            proc = subprocess.run(
                [zabotctl, "run", "start", str(cfg_path)],
                env=env,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                timeout=timeout_s + 45,
            )
            rc = proc.returncode
            out_text = proc.stdout or ""
        except subprocess.TimeoutExpired:
            rc = 124
        elapsed_ms = int((time.monotonic() - t0) * 1000)

        passed = False
        # Verify on any created integration branch or repo working tree.
        if rc == 0:
            branches = subprocess.check_output(
                ["git", "for-each-ref", "--format=%(refname:short)", "refs/heads/zabot/run/"],
                cwd=repo, text=True
            ).splitlines()
            if branches:
                chk_dir = tmp_path / "check"
                subprocess.run(["git", "worktree", "add", "-q", "--detach", str(chk_dir), branches[0]],
                               cwd=repo, check=False)
                if chk_dir.exists():
                    vr = subprocess.run(["python3", "-m", "unittest", "test_task.py"],
                                        cwd=chk_dir, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                    passed = vr.returncode == 0
            else:
                vr = subprocess.run(["python3", "-m", "unittest", "test_task.py"],
                                    cwd=repo, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                passed = vr.returncode == 0

        stream_id = f"task:{tier_name}-{prof_id}"
        with out_journal.open("a", encoding="utf-8") as jf:
            jf.write(json.dumps({
                "type": "router.decision_recorded",
                "stream_id": stream_id,
                "payload": {
                    "selected_profile": prof_id,
                    "selected_agent": agent,
                    "selected_model": model,
                    "selected_effort": effort,
                    "role": tier["role"],
                    "estimated_savings_pct": 0.0,
                },
            }) + "\n")
            jf.write(json.dumps({
                "type": "orchestration.task_finished",
                "stream_id": stream_id,
                "payload": {"status": "completed" if passed else "failed", "duration_ms": elapsed_ms},
            }) + "\n")

        rec = {
            "tier": tier_name,
            "agent": agent,
            "model": model,
            "effort": effort,
            "rc": rc,
            "passed": passed,
            "duration_s": round(elapsed_ms / 1000.0, 2),
        }
        if rc != 0 and out_text:
            rec["error_tail"] = out_text.strip().splitlines()[-1][:240]
        return rec


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--zabotctl", required=True)
    ap.add_argument("--tiers", default="tier1_easy_bug,tier2_algo_concurrency,tier3_multifile_refactor")
    ap.add_argument("--matrix", required=True, help="Comma-separated agent:model:effort specs")
    ap.add_argument("--cmd", default="opencode")
    ap.add_argument("--args", default="acp")
    ap.add_argument("--timeout-s", type=int, default=120)
    ap.add_argument("--out-dir", default="")
    ap.add_argument("--list-tiers", action="store_true")
    args = ap.parse_args()

    if args.list_tiers:
        for k, v in TIERS.items():
            print(f"{k}\trole={v['role']}\tverify={v['verify']}")
        return 0

    out_dir = Path(args.out_dir) if args.out_dir else Path(tempfile.mkdtemp(prefix="zabot-cal-out-"))
    out_dir.mkdir(parents=True, exist_ok=True)
    journal = out_dir / "calibration.jsonl"
    report = out_dir / "report.md"

    tiers = [t.strip() for t in args.tiers.split(",") if t.strip() in TIERS]
    rows = []
    for spec in args.matrix.split(","):
        spec = spec.strip()
        if not spec:
            continue
        parts = spec.split(":")
        if len(parts) < 2:
            continue
        agent = parts[0]
        model = parts[1]
        effort = parts[2] if len(parts) >= 3 else "default"
        for tier_name in tiers:
            r = run_case(args.zabotctl, tier_name, agent, model, effort,
                         args.cmd, args.args.split(), args.timeout_s, journal)
            rows.append(r)
            print(json.dumps(r), flush=True)

    lines = ["# 3-Tier Auto Router Calibration Report\n",
             "| Tier | Model | Effort | Pass | Duration (s) | Exit |",
             "|---|---|---|---|---|---|"]
    for r in rows:
        lines.append(f"| `{r['tier']}` | `{r['model']}` | `{r['effort']}` | {'PASS' if r['passed'] else 'FAIL'} | {r['duration_s']} | {r['rc']} |")
    report.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"Journal: {journal}\nReport: {report}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
