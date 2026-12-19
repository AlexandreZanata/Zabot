#!/usr/bin/env python3
"""Tests of the benchmark harness's quota probe (bench/goals/run_bench.py) with the fake ACP agent.

The probe sends one short ACP turn per real profile before a batch and skips the runs whose profiles answer with a
quota error. No real model is called (INV-01). Usage:

    python3 -I tests/goals/test_bench_probe.py
"""

import importlib.util
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
FAKE = os.path.join(ROOT, "tests", "fakes", "fake_acp_agent.py")

_spec = importlib.util.spec_from_file_location("run_bench", os.path.join(ROOT, "bench", "goals", "run_bench.py"))
run_bench = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(run_bench)


def fake(mode, **extra):
    return dict({"agent": "fake", "command": sys.executable, "args": ["-I", FAKE, "--mode", mode], "tier": "main"},
                **extra)


class ProbeTest(unittest.TestCase):
    def probe(self, profile, timeout_s=30):
        kind, detail, secs = run_bench.probe_profile(profile, timeout_s)
        self.assertLess(secs, timeout_s + 5)
        return kind, detail

    def test_answering_agent_is_ok(self):
        self.assertEqual(self.probe(fake("improve"))[0], "ok")

    def test_usage_limit_error_is_quota(self):
        kind, detail = self.probe(fake("quota"))
        self.assertEqual(kind, "quota")
        self.assertIn("usage limit", detail)

    def test_crashing_agent_is_exited_not_quota(self):
        self.assertEqual(self.probe(fake("crash"))[0], "exited")

    def test_hanging_agent_times_out(self):
        self.assertEqual(self.probe(fake("hang"), timeout_s=3)[0], "timeout")

    def test_missing_command_fails(self):
        profile = {"agent": "x", "command": "/nonexistent/zabot-agent", "args": [], "tier": "main"}
        self.assertEqual(self.probe(profile)[0], "failed")

    def test_test_profiles_are_not_probed(self):
        profiles = {"real": fake("improve"), "broken": fake("crash", tier="test")}
        self.assertEqual(sorted(run_bench.probe_profiles(["real", "broken"], profiles, 30)), ["real"])


class GateTest(unittest.TestCase):
    def test_profiles_of_structures(self):
        scen = run_bench.load_scenario("steps")
        self.assertEqual(run_bench.profiles_of(scen, "solo:ds"), ["ds"])
        self.assertEqual(run_bench.profiles_of(scen, "effort:muse:high"), ["muse"])
        self.assertEqual(run_bench.profiles_of(scen, "duel"), ["ds", "muse"])
        self.assertIn("ds-free", run_bench.profiles_of(scen, "free-subagents"))

    def test_runs_with_an_exhausted_profile_are_skipped(self):
        tasks = [("steps", "solo:ds", 1), ("steps", "solo:muse", 1), ("steps", "duel", 1), ("steps", "solo:ds", 2)]
        uses = {("steps", "solo:ds"): ["ds"], ("steps", "solo:muse"): ["muse"], ("steps", "duel"): ["ds", "muse"]}
        probes = {"ds": ("quota", "limit", 1.0), "muse": ("timeout", "slow", 120.0)}
        kept, skipped = run_bench.drop_exhausted(tasks, uses, probes)
        self.assertEqual(kept, [("steps", "solo:muse", 1)])
        self.assertEqual(skipped, [("steps", "solo:ds", 1), ("steps", "duel", 1), ("steps", "solo:ds", 2)])


if __name__ == "__main__":
    unittest.main()
