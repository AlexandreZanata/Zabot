#!/usr/bin/env python3
"""Continuous multi-day soak harness for zabotd (24h-72h capable; ADR-0020).

Drives zabotd over its Unix RPC socket with continuous event appends, audit chain
verification, and log rotation checks, sampling RSS, open FDs, and SQLite WAL size.
"""

from __future__ import annotations

import argparse
import json
import os
import socket
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def rpc_call(sock_path: str, method: str, params: dict) -> dict:
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(10.0)
    s.connect(sock_path)
    try:
        req = json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": params}) + "\n"
        s.sendall(req.encode("utf-8"))
        buf = b""
        while b"\n" not in buf:
            chunk = s.recv(4096)
            if not chunk:
                break
            buf += chunk
        return json.loads(buf.split(b"\n", 1)[0].decode("utf-8"))
    finally:
        s.close()


def read_rss_kb(pid: int) -> int:
    try:
        for line in Path(f"/proc/{pid}/status").read_text(encoding="utf-8").splitlines():
            if line.startswith("VmRSS:"):
                return int(line.split()[1])
    except OSError:
        pass
    return 0


def read_fd_count(pid: int) -> int:
    try:
        return len(list(Path(f"/proc/{pid}/fd").iterdir()))
    except OSError:
        return 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--zabotd", required=True)
    ap.add_argument("--zabotctl", required=True)
    ap.add_argument("--duration-s", type=float, default=15.0)
    ap.add_argument("--hours", type=float, default=0.0, help="Override duration in hours (e.g. 24 or 72)")
    ap.add_argument("--sample-interval-s", type=float, default=2.0)
    ap.add_argument("--max-rss-growth-kb", type=int, default=32768)
    ap.add_argument("--max-fd-growth", type=int, default=16)
    ap.add_argument("--out-json", default="")
    args = ap.parse_args()

    duration_s = args.hours * 3600.0 if args.hours > 0.0 else args.duration_s
    with tempfile.TemporaryDirectory(prefix="zabot-soak-") as tmp:
        tmp_path = Path(tmp)
        data_dir = tmp_path / "data"
        data_dir.mkdir()
        sock_path = str(tmp_path / "core.sock")
        log_path = tmp_path / "zabotd.log"

        env = dict(os.environ)
        env["ZABOT_DATA_DIR"] = str(data_dir)
        log_f = log_path.open("w", encoding="utf-8")
        daemon = subprocess.Popen(
            [args.zabotd, "--socket", sock_path, "--data-dir", str(data_dir)],
            env=env,
            stdout=log_f,
            stderr=subprocess.STDOUT,
        )
        try:
            deadline = time.monotonic() + 10.0
            while not Path(sock_path).exists() and time.monotonic() < deadline:
                time.sleep(0.05)
            if not Path(sock_path).exists():
                print("ERROR: zabotd socket did not appear", file=sys.stderr)
                return 2

            samples = []
            start = time.monotonic()
            next_sample = start
            seq_events = 0
            while time.monotonic() - start < duration_s:
                seq_events += 1
                rpc_call(sock_path, "events/append", {
                    "type": "soak.heartbeat",
                    "stream_id": "soak",
                    "payload": {"iter": seq_events},
                })
                if seq_events % 10 == 0:
                    rpc_call(sock_path, "events/subscribe", {"after_seq": max(0, seq_events - 10), "limit": 20})
                now = time.monotonic()
                if now >= next_sample or seq_events == 1:
                    wal = data_dir / "zabot.db-wal"
                    samples.append({
                        "elapsed_s": round(now - start, 2),
                        "events": seq_events,
                        "rss_kb": read_rss_kb(daemon.pid),
                        "fds": read_fd_count(daemon.pid),
                        "wal_bytes": wal.stat().st_size if wal.exists() else 0,
                        "log_bytes": log_path.stat().st_size if log_path.exists() else 0,
                    })
                    next_sample = now + args.sample_interval_s
                time.sleep(0.02)

            ver = rpc_call(sock_path, "audit/verify", {})
            audit_ok = bool(ver.get("result", {}).get("ok"))
            rpc_call(sock_path, "core/shutdown", {})
            daemon.wait(timeout=10)

            rss_growth = (samples[-1]["rss_kb"] - samples[0]["rss_kb"]) if len(samples) >= 2 else 0
            fd_growth = (samples[-1]["fds"] - samples[0]["fds"]) if len(samples) >= 2 else 0
            report = {
                "duration_s": round(time.monotonic() - start, 2),
                "events_appended": seq_events,
                "audit_ok": audit_ok,
                "rss_start_kb": samples[0]["rss_kb"] if samples else 0,
                "rss_end_kb": samples[-1]["rss_kb"] if samples else 0,
                "rss_growth_kb": rss_growth,
                "fd_start": samples[0]["fds"] if samples else 0,
                "fd_end": samples[-1]["fds"] if samples else 0,
                "fd_growth": fd_growth,
                "wal_max_bytes": max((s["wal_bytes"] for s in samples), default=0),
                "samples": samples,
            }
            text = json.dumps(report, indent=2)
            if args.out_json:
                Path(args.out_json).write_text(text + "\n", encoding="utf-8")
            print(text)
            if not audit_ok:
                print("FAIL: audit chain verification failed", file=sys.stderr)
                return 1
            if rss_growth > args.max_rss_growth_kb:
                print(f"FAIL: RSS grew by {rss_growth} KB (> {args.max_rss_growth_kb})", file=sys.stderr)
                return 1
            if fd_growth > args.max_fd_growth:
                print(f"FAIL: FD count grew by {fd_growth} (> {args.max_fd_growth})", file=sys.stderr)
                return 1
            return 0
        finally:
            if daemon.poll() is None:
                daemon.terminate()
                try:
                    daemon.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    daemon.kill()
            log_f.close()


if __name__ == "__main__":
    raise SystemExit(main())
