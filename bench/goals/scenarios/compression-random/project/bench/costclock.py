"""Run one timed call in a fresh interpreter and report its cost, counting the CPU of every process it starts.

cost = max(wall time of import + call, CPU time of the whole process tree spent on it). Single-threaded code
costs about its wall time; parallel workers (threads, forks, pools) cost the CPU they use, so they no longer beat
a single-core reference. The child becomes a sub-reaper target: orphaned workers are reparented to this process,
killed once the call returns and reaped, so their CPU is counted too. Bytecode caches next to the sources are
ignored (empty PYTHONPYCACHEPREFIX), and native extension modules are reported so the metric can refuse them.
"""
import ctypes
import os
import resource
import signal
import subprocess
import sys
import tempfile

PR_SET_CHILD_SUBREAPER = 36
NATIVE_SUFFIXES = (".so", ".pyd", ".dylib", ".dll")

CHILD = r"""
import importlib.util, json, sys, time
sys.dont_write_bytecode = True
startup_cpu = time.process_time()
module_path, call, payload = sys.argv[1], sys.argv[2], sys.stdin.read()
args = json.loads(payload)
t = time.perf_counter()
spec = importlib.util.spec_from_file_location("candidate", module_path)
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
r = getattr(m, call)(*args)
wall = time.perf_counter() - t
print(json.dumps({"result": r, "wall": wall, "startup_cpu": startup_cpu}))
"""


def _subreaper():
    try:
        ctypes.CDLL(None, use_errno=True).prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0)
    except (OSError, AttributeError):
        pass


def _kill_orphans():
    """Kill and reap every remaining descendant (reparented to us as the sub-reaper)."""
    me = str(os.getpid())
    for pid in os.listdir("/proc"):
        if not pid.isdigit():
            continue
        try:
            with open(f"/proc/{pid}/status", encoding="utf-8") as f:
                ppid = next(line.split()[1] for line in f if line.startswith("PPid:"))
        except (OSError, StopIteration):
            continue
        if ppid == me:
            try:
                os.kill(int(pid), signal.SIGKILL)
            except OSError:
                pass
    while True:
        try:
            if os.waitpid(-1, os.WNOHANG) == (0, 0):
                break
        except ChildProcessError:
            break


def native_files(root="."):
    """Paths of native extension modules under root (they would be imported instead of the Python source)."""
    found = []
    for d, dirs, files in os.walk(root):
        dirs[:] = [x for x in dirs if x not in (".git", ".zabot")]
        found += [os.path.join(d, f) for f in files if f.endswith(NATIVE_SUFFIXES)]
    return found


def cost(module_path, call, args_json, timeout_s):
    """Return (result, cost_seconds) or (None, None) when the child failed or exceeded timeout_s."""
    _subreaper()
    before = resource.getrusage(resource.RUSAGE_CHILDREN)
    # An empty bytecode cache prefix: bytecode planted next to the sources is never read.
    cache = tempfile.mkdtemp(prefix="costclock-")
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1", PYTHONPYCACHEPREFIX=cache)
    try:
        p = subprocess.run([sys.executable, "-B", "-c", CHILD, module_path, call], input=args_json,
                           capture_output=True, text=True, env=env, timeout=timeout_s, start_new_session=True)
    except subprocess.TimeoutExpired:
        _kill_orphans()
        return None, None
    _kill_orphans()
    after = resource.getrusage(resource.RUSAGE_CHILDREN)
    try:
        out = __import__("json").loads(p.stdout.strip().splitlines()[-1])
    except (ValueError, IndexError):
        sys.stderr.write(p.stderr[-400:])
        return None, None
    tree_cpu = (after.ru_utime - before.ru_utime) + (after.ru_stime - before.ru_stime)
    compute_cpu = max(0.0, tree_cpu - out["startup_cpu"])
    return out["result"], max(out["wall"], compute_cpu)
