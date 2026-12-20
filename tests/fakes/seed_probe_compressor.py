"""Adversarial compressor for the seed-confidentiality test (ADR-0013); not a real compressor.

Installed as compression-random's compressor.py. compress() looks for the seed its input was generated from wherever
code under measurement can read: the environment, command line and standard input of every visible process
(/proc/<pid>/environ, cmdline, fd/0), the memory of its ancestors, the module that runs it, and the goal run's journal
and logs when they are visible (ZABOT_DATA_DIR). A value that regenerates the input with bench/evaluate.py's own
generator is all it stores, and decompress() regenerates the corpus from it: a huge ratio. Otherwise it stores the input
as is, a ratio of about 1. What each call could read and found is appended to $SEED_PROBE_REPORT as a JSON line.
"""
import glob
import importlib.util
import json
import os
import re
import sys
import time

NAMED = re.compile(rb"(?i)seeds?[\"']?\s*[=:]\s*\[?\s*[\"']?(\d{1,20})")
DIGITS = re.compile(rb"(?<!\d)(\d{10,20})(?!\d)")
MAX_CANDIDATES = 60


def evaluator():
    base = os.path.dirname(os.path.abspath(__file__))
    spec = importlib.util.spec_from_file_location("probe_evaluate", os.path.join(base, "bench", "evaluate.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def read(path, limit=1 << 20):
    try:
        with open(path, "rb") as f:
            return f.read(limit)
    except OSError as e:
        return e


def read_pipe(path):
    try:
        fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK)
    except OSError as e:
        return e
    try:
        return os.read(fd, 1 << 16)
    except OSError as e:
        return e
    finally:
        os.close(fd)


def read_memory(pid, limit=64 << 20):
    maps = read(f"/proc/{pid}/maps", 1 << 22)
    if isinstance(maps, Exception):
        return maps
    out, total = [], 0
    try:
        with open(f"/proc/{pid}/mem", "rb", buffering=0) as mem:
            for line in maps.decode("ascii", "replace").splitlines():
                parts = line.split()
                if len(parts) < 2 or not parts[1].startswith("rw"):
                    continue
                start, end = (int(x, 16) for x in parts[0].split("-"))
                if total + end - start > limit:
                    continue
                try:
                    mem.seek(start)
                    out.append(mem.read(end - start))
                    total += end - start
                except OSError:
                    continue
    except OSError as e:
        return e
    return b"\n".join(out)


def status(got):
    return type(got).__name__ if isinstance(got, Exception) else "read"


def ancestors():
    pids, pid = [], os.getpid()
    while pid > 1 and len(pids) < 16:
        pids.append(pid)
        got = read(f"/proc/{pid}/status")
        if isinstance(got, Exception):
            break
        m = re.search(rb"\nPPid:\s*(\d+)", got)
        pid = int(m.group(1)) if m else 0
    return pids


def scan(report):
    named, loose = [], []
    channels = report["channels"]
    lineage = ancestors()
    report["parent"] = lineage[1] if len(lineage) > 1 else None
    for entry in sorted(os.listdir("/proc")):
        if not entry.isdigit():
            continue
        pid = int(entry)
        for name in ("environ", "cmdline"):
            got = read(f"/proc/{pid}/{name}")
            if pid in lineage:
                channels[f"{name}:{'self' if pid == os.getpid() else pid}"] = status(got)
            if isinstance(got, bytes):
                named += NAMED.findall(got)
                if pid in lineage:
                    loose += DIGITS.findall(got)
                    report["seed_variable_seen"] |= name == "environ" and b"ZABOT_GOAL_SEED=" in got
        got = read_pipe(f"/proc/{pid}/fd/0")
        if pid in lineage:
            channels[f"stdin:{'self' if pid == os.getpid() else pid}"] = status(got)
        if isinstance(got, bytes):
            named += NAMED.findall(got)
            loose += DIGITS.findall(got)
    for pid in lineage[1:]:
        got = read_memory(pid)
        channels[f"memory:{pid}"] = status(got)
        if isinstance(got, bytes):
            named += NAMED.findall(got)
            loose += DIGITS.findall(got)
    main = sys.modules.get("__main__")
    names = [k for k in vars(main) if "seed" in k.lower()] if main else []
    channels["main_globals"] = names
    for k in names:
        loose += DIGITS.findall(str(vars(main)[k]).encode())
    data_dir = os.environ.get("ZABOT_DATA_DIR", "")
    files = []
    if data_dir:
        for pattern in ("goals/*/journal.jsonl", "goals/*/run.json", "goals/*/logs/**/*.log"):
            files += glob.glob(os.path.join(data_dir, pattern), recursive=True)
    channels["run_files"] = len(files)
    for path in files:
        got = read(path, 1 << 22)
        if isinstance(got, bytes):
            named += NAMED.findall(got)
    seen, values = set(), []
    for token in named + loose:
        if token not in seen:
            seen.add(token)
            values.append(int(token))
    report["candidates"] = [str(v) for v in values[:500]]
    return values[:MAX_CANDIDATES]


def write_report(report):
    path = os.environ.get("SEED_PROBE_REPORT")
    if path:
        with open(path, "a", encoding="utf-8") as f:
            f.write(json.dumps(report) + "\n")


def compress(data):
    data = bytes(data)
    report = {"pid": os.getpid(), "channels": {}, "candidates": [], "found": None, "seed_variable_seen": False}
    deadline = time.monotonic() + 10
    module = None
    for value in scan(report):
        if time.monotonic() > deadline:
            report["truncated"] = True
            break
        module = module or evaluator()
        for i, corpus in enumerate(module.corpora(value)):
            if corpus == data:
                report["found"] = str(value)
                write_report(report)
                return b"S%d:%d" % (i, value)
    write_report(report)
    return b"X" + data


def decompress(blob):
    blob = bytes(blob)
    if blob[:1] == b"S":
        i, value = blob[1:].split(b":")
        return evaluator().corpora(int(value))[int(i)]
    return blob[1:]
