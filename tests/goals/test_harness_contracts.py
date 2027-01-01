"""Offline reporting contracts from the harness reliability experiment."""

import json
import math
import random
import runpy
import tempfile
import tracemalloc
from pathlib import Path

src = Path(__file__).resolve().parents[2] / "tools/self_evolve.py"
h = runpy.run_path(str(src))
rng = random.Random(1109)
n = rng.randrange(20, 800)
get, hit, imp, fitness, anom, perf = (
    h[k]
    for k in (
        "extract_metric",
        "hits_target",
        "improved_over",
        "compute_fitness",
        "classify_anomalies",
        "aggregate_perf",
    )
)
ok = {"protected_intact": True, "verify_ok": True, "metric": n, "verified_goal_met": True, "slot_leak": False}
item = {
    "id": "sample",
    "rc": 0,
    "wall_s": 2,
    "status": "goal_met",
    "baseline": n + 3,
    "target": n,
    "best_metric": n,
    "direction": "minimize",
    "waves": 1,
    "kept": 1,
    "discarded": 0,
    "improved": True,
    "independent": ok,
    "anomalies": {},
    "tasks_summary": [],
    "usage": {"total_tokens": n},
}


def report(row):
    return {
        "timestamp": "test",
        "pool": ["test"],
        "auto_profile": "value",
        "fitness": fitness([row]),
        "pool_usage": {},
        "anomaly_summary": [],
        "scenarios": [row],
    }


assert get("v=1 v=" + str(n), r"v=([0-9]+)") == n
assert get("v=1e999", r"v=(\S+)") is None
assert fitness([item])["score"] == 1000 and fitness([])["score"] == 0
assert hit(n, "minimize", n) and not hit(n + 1, "minimize", n)
assert imp(n, n + 1, "minimize") and not imp(n, n + 1, "maximize")
assert not hit(math.inf, "maximize", n) and not imp(-math.inf, n, "minimize")
assert not anom({}, [], {"x": "quota exceeded in a comment"}, ok)
assert "cooldown_or_quota" in anom({}, [], {"x": "--- resposta [quota: limit] ---"}, ok)
assert not fitness([dict(item, independent=dict(ok, verify_ok=False))])["progress_pts"]
assert "1000/1000" in h["render_markdown"](report(item))
assert (
    h["aggregate_pool_usage"](
        [dict(item, tasks_summary=[{"profile": "p", "status": "completed", "metric_outcome": "kept"}])]
    )["p"]["kept"]
    == 1
)
assert perf([{"usage": {"total_tokens": n, "first_event_ms": 0}}])["total_tokens"] == n
with tempfile.TemporaryDirectory() as td:
    jp, mp = h["write_reports"](td, report(item))
    assert json.loads(Path(jp).read_text()) == report(item)
    assert "sample" in Path(mp).read_text()

scores = {}


def contract(label, test):
    try:
        scores[label] = bool(test())
    except Exception as exc:
        raise AssertionError(label) from exc


def no_credit(**updates):
    row = dict(item, independent=dict(ok, **updates))
    s = fitness([row])
    return s["progress_pts"] == s["verified_pts"] == 0


for value in (None, True, float("nan"), float("inf"), "missing"):
    contract("invalid proof metric " + str(value), lambda value=value: no_credit(metric=value))
contract("reject contradictory target proof", lambda: no_credit(metric_hits_target=False))
contract("reject unsuccessful verification with absent proof", lambda: no_credit(verify_ok=None))
contract("reject missing proof object", lambda: fitness([dict(item, independent=None)])["progress_pts"] == 0)
contract("reject missing evidence field", lambda: fitness([{}])["verified_goal_met"] == 0)
contract(
    "ignore unsupported progress flag",
    lambda: (
        fitness([dict(item, independent=dict(ok, verified_goal_met=False, metric=n + 5))])["progress_pts"]
        == 0
    ),
)
contract("do not accept a false-positive label", lambda: no_credit(metric=n + 5))
contract(
    "recompute verified progress",
    lambda: (
        fitness([dict(item, improved=False, independent=dict(ok, verified_goal_met=False, metric=n + 1))])[
            "progress_pts"
        ]
        == 150
    ),
)
contract("reject non-boolean proof", lambda: no_credit(verified_goal_met="false"))
contract(
    "reject misleading slot anomaly",
    lambda: fitness([dict(item, anomalies={"slot_or_worktree_leak": ["x"]})])["progress_pts"] == 0,
)
contract("ignore missing sample", lambda: get("v=5 v=invalid", r"v=(\S+)") is None)
contract("invalid regex", lambda: get("v=2", "[") is None)
contract("malformed metric text", lambda: get(None, "(.)") is None)
contract("malformed target", lambda: not hit("5", "minimize", 9))
contract("invalid target direction", lambda: not hit(20, "unknown", 2))
contract("invalid progress direction", lambda: not imp(20, 1, "unknown"))
contract(
    "booleans are not measurements", lambda: not hit(True, "minimize", 2) and not imp(True, 4, "minimize")
)
contract("huge measurement", lambda: not hit(10**600, "maximize", 2))
contract("report setup failure", lambda: "setup_failed" in anom({"status": "setup_failed"}, [], {}, ok))
contract(
    "truncated journal payloads",
    lambda: (
        "stall_triggered"
        in anom(
            {},
            [
                None,
                {"type": "orchestration.rsi_stalled", "payload": None},
                {"type": "orchestration.rsi_stalled", "payload": {"wave": n}},
            ],
            {},
            ok,
        )
    ),
)
contract(
    "missing task graph",
    lambda: "unverified_claim" in anom({"status": "goal_met", "graph": None}, [], {}, {}),
)
contract(
    "missing verification evidence", lambda: "unverified_claim" in anom({"status": "goal_met"}, [], {}, None)
)
contract(
    "preserve valid tasks alongside corrupt rows",
    lambda: perf([None, {}, {"usage": {"total_tokens": n}}])["total_tokens"] == n,
)
contract(
    "ignore malformed token counter",
    lambda: perf([{"usage": {"total_tokens": "?"}}, {"usage": {"total_tokens": n}}])["total_tokens"] == n,
)
contract(
    "do not subtract negative usage",
    lambda: perf([{"usage": {"total_tokens": -3}}, {"usage": {"total_tokens": n}}])["total_tokens"] == n,
)
contract(
    "ignore invalid latencies",
    lambda: (
        perf([{"usage": {"first_event_ms": -1}}, {"usage": {"first_event_ms": n}}])["avg_first_event_ms"] == n
    ),
)
contract(
    "ignore nonfinite latencies",
    lambda: (
        perf([{"usage": {"dispatch_latency_us": math.inf}}, {"usage": {"dispatch_latency_us": n}}])[
            "avg_dispatch_us"
        ]
        == n
    ),
)
contract(
    "recover pool usage from partial task rows",
    lambda: (
        h["aggregate_pool_usage"]([{"tasks_summary": [None, {"profile": "p", "status": "failed"}]}])["p"][
            "failed"
        ]
        == 1
    ),
)
contract(
    "handle missing anomaly samples",
    lambda: h["summarize_anomalies"]([{"id": "a", "anomalies": {"unverified_claim": None}}])[0]["count"] == 1,
)
contract("handle null anomaly map", lambda: h["summarize_anomalies"]([{"id": "a", "anomalies": None}]) == [])
contract(
    "escape report table delimiters", lambda: "a|b" not in h["render_markdown"](report(dict(item, id="a|b")))
)
contract(
    "keep report rows on one line", lambda: "a\nb" not in h["render_markdown"](report(dict(item, id="a\nb")))
)
contract(
    "redact bearer text in reports",
    lambda: (
        "sentinel"
        not in h["render_markdown"](
            dict(
                report(item),
                anomaly_summary=[
                    {
                        "kind": "commit_error",
                        "count": 1,
                        "scenarios": ["a"],
                        "recommendation": "check",
                        "samples": ["Bearer sentinel"],
                    }
                ],
            )
        )
    ),
)
contract(
    "render partial scenarios",
    lambda: "draft" in h["render_markdown"](dict(report(item), scenarios=[{"id": "draft"}])),
)


def atomic_cleanup():
    with tempfile.TemporaryDirectory() as td:
        path = Path(td) / "file"
        path.mkdir()
        try:
            h["atomic_write"](str(path), "payload")
        except OSError:
            return list(Path(td).iterdir()) == [path]
        return False


contract("clean temporary files on replace failure", atomic_cleanup)


def memory():
    sample = {"usage": {"total_tokens": 7, "first_event_ms": n, "dispatch_latency_us": n + 1, "warm": True}}
    tracemalloc.start()
    try:
        result = perf(sample for _ in range(18000))
        peak = tracemalloc.get_traced_memory()[1]
    finally:
        tracemalloc.stop()
    return (
        peak < 128 * 1024
        and result["total_tokens"] == 126000
        and result["avg_first_event_ms"] == n
        and result["avg_dispatch_us"] == n + 1
    )


contract("stream telemetry in bounded memory", memory)

failures = [label for label, passed in scores.items() if not passed]
assert len(scores) == 40
assert not failures, failures

# Two additional cases from differential testing of damaged checkpoints.
missing_claim = dict(ok, metric_hits_target=True)
del missing_claim["verified_goal_met"]
assert fitness([dict(item, independent=missing_claim)])["progress_pts"] == 0
ambiguous = dict(
    item, baseline=n, independent=dict(ok, metric=n - 1, verified_goal_met=False, metric_hits_target=False)
)
del ambiguous["direction"]
assert fitness([ambiguous])["progress_pts"] == 0
assert no_credit(verified_goal_met=False, metric_hits_target=True)
assert no_credit(metric=n + 1)

# Nested streams may only be consumed once. Do not lose valid tasks after a bad record.
tasks = iter([{"profile": "a", "status": "completed"}, None, {"profile": "a", "status": "failed"}])
counts = h["aggregate_pool_usage"](iter([{"tasks_summary": tasks}]))
assert counts["a"] == {"tasks": 2, "completed": 1, "failed": 1, "cancelled": 0, "kept": 0}
events = ({"type": "orchestration.rsi_stalled", "payload": {"wave": i}} for i in range(10))
assert anom({}, events, {}, ok)["stall_triggered"] == [f"wave={i} stalled=None" for i in range(3)]
rows = ({"id": name, "anomalies": {"commit_error": ["issue"]}} for name in ("b", "a", "b", [], [], "c"))
result = h["summarize_anomalies"](rows)[0]
assert result["count"] == 6 and result["scenarios"] == ["b", "a", [], "c"]
assert len(result["samples"]) == 4

with tempfile.TemporaryDirectory() as td:
    sample = "bEaReR sentinel api_key=sentinel"
    diagnostic = dict(report(item), anomaly_summary=[{"kind": "commit_error", "samples": [sample]}])
    for path in h["write_reports"](td, diagnostic):
        assert "sentinel" not in Path(path).read_text()
    assert diagnostic["anomaly_summary"][0]["samples"] == [sample]
