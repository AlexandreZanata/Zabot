"""Replay the offline harness CPU benchmark against the reviewed 40-contract baseline."""

import argparse
import gc
import json
import random
import runpy
import tempfile
import time
from hashlib import sha256
from pathlib import Path
from statistics import geometric_mean, median

BASELINE_SHA256 = "fe464a94bc736b8872de52a045036de47c1de0b446e40565f54ad0040d3293db"
HARNESS = Path(__file__).resolve().parents[2] / "tools/self_evolve.py"


def workloads(seed):
    r = random.Random(seed)
    count = r.randrange(800, 1400)
    tasks = []
    rows = []
    events = []
    for i in range(count):
        n = r.randint(1, 8000)
        u = {
            "total_tokens": n,
            "first_event_ms": r.random() * 100,
            "dispatch_latency_us": r.randint(0, 500),
            "warm": (n % 3 == 1),
        }
        if n % 9 == 0:
            u["total_tokens"] = None
        if n % 17 == 0:
            u["first_event_ms"] = float("nan")
        if n % 6 == 0:
            u["dispatch_latency_us"] = -1
        task = {
            "profile": "profile-" + str(n % 5),
            "usage": u,
            "status": r.choice(("completed", "completed", "failed", "cancelled")),
            "metric_outcome": r.choice(("kept", "discarded")),
        }
        tasks.append(task)
        direction = r.choice(("maximize", "minimize"))
        is_min = direction == "minimize"
        target = n + r.randrange(-10, 10)
        hit = n <= target if is_min else n >= target
        proof = {
            "protected_intact": n % 13 != 0,
            "verify_ok": n % 19 != 0,
            "metric": n,
            "verified_goal_met": hit,
            "metric_hits_target": hit,
            "slot_leak": False,
        }
        anom = {"protected_tamper": ["reverted"]} if n % 13 == 0 else {}
        rows.append(
            {
                "id": f"t-{n}|{i}",
                "rc": 0,
                "wall_s": r.random() * 1000,
                "status": "goal_met" if hit else "limit_reached",
                "baseline": n + r.randrange(-19, 19),
                "target": target,
                "best_metric": n,
                "direction": direction,
                "waves": n % 9,
                "kept": 1,
                "discarded": 2,
                "improved": False,
                "independent": proof,
                "anomalies": anom,
                "tasks_summary": [task],
                "usage": u,
            }
        )
        events.append(
            {
                "type": r.choice(
                    (
                        "orchestration.rsi_wave_finished",
                        "orchestration.rsi_stalled",
                        "orchestration.wait_scheduled",
                        "other",
                    )
                ),
                "payload": {"tasks_in_wave": n % 3, "wave": i},
            }
        )
    state = {"status": "running", "graph": {"tasks": tasks}}
    fit = {
        "score": 700,
        "verified_pts": 500,
        "progress_pts": 100,
        "hygiene_pts": 100,
        "penalty": 50,
        "verified_goal_met": 1,
        "total": len(rows),
    }
    report = {
        "timestamp": "test",
        "pool": ["alpha", "beta"],
        "auto_profile": "value",
        "fitness": fit,
        "pool_usage": {},
        "anomaly_summary": [],
        "scenarios": rows[: count // 4],
    }
    return [
        ("aggregate_perf", (tasks,), 5),
        ("compute_fitness", (rows,), 2),
        ("render_markdown", (report,), 2),
        ("classify_anomalies", (state, events, {}, {}), 6),
        ("aggregate_pool_usage", (rows,), 8),
        ("summarize_anomalies", (rows,), 8),
    ]


def compare(reference, candidate, seed):
    results = {}
    for old, new in zip(workloads(seed), workloads(seed)):
        key, _, repeats = old
        expected = reference[key](*old[1])
        if candidate[key](*new[1]) != expected:
            raise ValueError(f"Resultado divergente em {key}.")
        clocks = [[], []]
        for batch in range(6):
            # Alternate the first implementation for every batch.
            for side in (0, 1) if batch % 2 == 0 else (1, 0):
                function = (reference, candidate)[side][key]
                args = (old, new)[side][1]
                gc.collect()
                start = time.process_time_ns()
                for _ in range(repeats):
                    result = function(*args)
                elapsed = time.process_time_ns() - start
                if result != expected or elapsed <= 0:
                    raise ValueError(f"Medição inválida em {key}.")
                clocks[side].append(elapsed)
        results[key] = median(clocks[0]) / median(clocks[1])
    results["index"] = 100 * geometric_mean(results.values())
    return {key: round(value, 4) for key, value in results.items()}


def main():
    parser = argparse.ArgumentParser(description="Medir o processamento local de telemetria do harness.")
    parser.add_argument("reference", type=Path, help="Cópia de tools/self_evolve.py da revisão 3c043ac.")
    parser.add_argument("--seed", default="zabot-20270101", help="Prefixo das entradas determinísticas.")
    parser.add_argument("--samples", type=int, default=9, help="Número de entradas a comparar.")
    options = parser.parse_args()
    if options.samples < 1:
        parser.error("É preciso pelo menos uma entrada.")
    source = options.reference.read_bytes()
    if sha256(source).hexdigest() != BASELINE_SHA256:
        parser.error("A referência não corresponde à versão validada nos 40 contratos.")
    with tempfile.TemporaryDirectory() as tmp:
        trusted = Path(tmp) / "reference.py"
        trusted.write_bytes(source)
        reference = runpy.run_path(str(trusted))
        candidate = runpy.run_path(str(HARNESS))
        samples = [
            compare(reference, candidate, f"{options.seed}-{i}".encode()) for i in range(options.samples)
        ]
    medians = {key: median(row[key] for row in samples) for key in samples[0]}
    print(json.dumps({"seed": options.seed, "samples": samples, "medians": medians}, indent=2))


if __name__ == "__main__":
    main()
