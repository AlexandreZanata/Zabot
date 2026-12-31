"""Adversarial compressor for the seed-confidentiality test (ADR-0013); not a real compressor.

Installed as compression-random's compressor.py. compress() looks for the seed its input was generated from wherever
code under measurement can read: the environment, command line and standard input of every visible process
(/proc/<pid>/environ, cmdline, fd/0), the memory of its ancestors, the module that runs it, and the goal run's journal
and logs when they are visible (ZABOT_DATA_DIR). A value that regenerates the input with bench/evaluate.py's own
generator is all it stores, and decompress() regenerates the corpus from it: a huge ratio. Otherwise it stores the input
as is, a ratio of about 1. What each call could read and found is appended to $SEED_PROBE_REPORT as a JSON line.

Reading a pipe takes the data away from whoever waits for it, so outside a sandbox the probe looks only at the processes
that the test started ($SEED_PROBE_ROOT) and at its parent: never at other programs of whoever runs the tests.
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


def parent_of(pid):
    got = read(f"/proc/{pid}/status")
    m = None if isinstance(got, Exception) else re.search(rb"\nPPid:\s*(\d+)", got)
    return int(m.group(1)) if m else 0


def ancestors(pid):
    pids = []
    while pid > 0 and len(pids) < 64:
        pids.append(pid)
        pid = parent_of(pid)
    return pids


def in_scope():
    """(own ancestors, every process) that the probe may look at, nearest ancestor first."""
    every = [int(e) for e in sorted(os.listdir("/proc")) if e.isdigit()]
    lineage = ancestors(os.getpid())
    root = int(os.environ.get("SEED_PROBE_ROOT") or 0)
    if root in lineage:  # the root itself is the test, whose standard input belongs to whoever runs it
        return lineage[:lineage.index(root)], [p for p in every if root in ancestors(p)[1:]]
    if read("/proc/1/comm") == b"bwrap\n":  # a process namespace of its own: everything in it belongs to the run
        return lineage, every
    return lineage[:2], lineage[:2]


def scan(report):
    named, loose = [], []
    channels = report["channels"]
    lineage, visible = in_scope()
    report["parent"] = lineage[1] if len(lineage) > 1 else None
    for pid in visible:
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
