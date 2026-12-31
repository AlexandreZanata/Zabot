#!/usr/bin/env python3
"""`kill -9` in the middle of a delivery loses nothing (ADR-0023). Uses `zabotctl session` with fake programs.

Each case kills at another moment. After it: the agent's file is in the workspace, in a local ref or on the remote; the
next run opens, and a delivery ends with the file on the remote, a receipt and no workspace. Temporary folders only (INV-15).
"""

import argparse
import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
FAKES = os.path.join(os.path.dirname(HERE), "fakes")


class Case:
    def __init__(self, zabotctl, zabotd):
        self.ctl, self.zabotd = zabotctl, zabotd
        self.tmp = tempfile.TemporaryDirectory(prefix="zabot-kill-")
        base = self.tmp.name
        self.repo, self.remote, self.data = (os.path.join(base, n) for n in ("repo", "remote.git", "data"))
        home = os.path.join(base, "home")
        programs = os.path.join(home, ".local", "bin")
        os.makedirs(programs)
        os.makedirs(self.repo)
        shutil.copy(os.path.join(FAKES, "fake_dev_agent.py"), os.path.join(programs, "opencode"))
        shutil.copy(os.path.join(FAKES, "fake_memory.py"), os.path.join(programs, "ai-memory"))
        self.env = {"HOME": home, "PATH": programs + ":/usr/local/bin:/usr/bin:/bin", "LANG": "C.UTF-8", "ZABOT_DATA_DIR": self.data,
                    "ZABOT_TEST_MEMORY_PROGRAM": os.path.join(programs, "ai-memory"),
                    "LD_LIBRARY_PATH": os.environ.get("LD_LIBRARY_PATH", "")}
        self.git("init", "-q", "-b", "main")
        self.git("config", "user.name", "Owner")
        self.git("config", "user.email", "owner@example.invalid")
        with open(os.path.join(self.repo, "a.txt"), "w", encoding="utf-8") as f:
            f.write("a\n")
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "first")
        self.git("init", "-q", "--bare", "-b", "main", self.remote)
        self.git("remote", "add", "origin", self.remote)
        self.git("push", "-q", "origin", "main")

    def git(self, *args, cwd=None):
        return subprocess.run(["git", *args], cwd=cwd or self.repo, env=self.env, check=True, capture_output=True, text=True).stdout.strip()

    def zabot(self, *args, check=True):
        r = subprocess.run([self.ctl, *args], env=self.env, capture_output=True, text=True, timeout=60)
        if check and r.returncode != 0:
            raise AssertionError(f"zabotctl {' '.join(args)}: {r.stderr or r.stdout}")
        return r.stdout

    def places(self):
        """Where the agent's file is."""
        found = []
        for root, _, files in os.walk(os.path.join(self.data, "workspaces")):
            if "obra.txt" in files:
                found.append("workspace")
        for name, folder in (("ref", self.repo), ("remote", self.remote)):
            refs = self.git("for-each-ref", "--format=%(refname)", cwd=folder).split()
            if any("obra.txt" in self.git("ls-tree", "-r", "--name-only", r, cwd=folder).split() for r in refs):
                found.append(name)
        return found

    def run(self, delay):
        project = json.loads(self.zabot("project", "add", self.repo, "--allow-write"))["project_id"]
        self.zabot("dev", "projects/update", json.dumps({"project_id": project, "remote_url": self.remote}))
        self.zabot("team", "set", "orchestrator=opencode", "heavy=opencode")
        session = json.loads(self.zabot("session", "new", project, "--temporary"))["session_id"]
        answer = self.zabot("session", "send", session, '!do [["write","obra.txt","obra\\n"],["say","obra feita"]]')
        assert "obra feita" in answer, f"the command did not show the answer: {answer!r}"
        p = subprocess.Popen([self.ctl, "session", "deliver", session, "--title", "Obra"], env=self.env,
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(delay)
        ended = p.poll() is not None
        p.send_signal(signal.SIGKILL)
        p.wait()
        places = self.places()
        assert places, f"kill after {delay}s: the work is nowhere"
        # A delivery that was already pushed ends by itself when Zabot runs again; one that was not is delivered again.
        status, shown = {}, {}
        core = subprocess.Popen([self.zabotd, "--data-dir", self.data, "--socket", os.path.join(self.data, "core.sock")], env=self.env,
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            deadline = time.time() + 25
            while time.time() < deadline:
                time.sleep(0.5)
                status = json.loads(self.zabot("disk", "status", "--json", check=False) or "{}")
                shown = json.loads(self.zabot("session", "show", session, check=False) or "{}")
                if shown.get("session", {}).get("state") == "idle":
                    if status.get("receipts") and status["receipts"][0]["cleaned_at_ms"]:
                        break
                    self.zabot("session", "deliver", session, "--title", "Obra", check=False)
        finally:
            core.terminate()
            core.wait(timeout=20)
        branches = [r for r in self.git("for-each-ref", "--format=%(refname:short)", "refs/heads", cwd=self.remote).split() if r != "main"]
        assert len(branches) == 1, f"kill after {delay}s: branches on the remote: {branches}"
        assert self.git("show", branches[0] + ":obra.txt", cwd=self.remote) == "obra"
        now = {k: shown.get("session", {}).get(k) for k in ("state", "state_reason")}
        said = [m.get("text", "")[:200] for m in shown.get("messages", [])][-4:]
        assert len(status["receipts"]) == 1, f"kill after {delay}s: {len(status['receipts'])} receipts; {now}; {said}"
        slots = [(p, sorted(os.listdir(p))) for p in (s["path"] for s in status["slots"]) if os.path.isdir(p)]
        assert status["receipts"][0]["cleaned_at_ms"] and not status["slots"], f"kill after {delay}s: the workspace is still there: {slots}; {now}; {said}"
        assert self.git("for-each-ref", "--format=%(refname)", "refs/heads") == "refs/heads/main"
        assert self.git("status", "--porcelain") == ""
        return f"kill after {delay:.2f}s ({'ended' if ended else 'running'}): the work was in {'+'.join(places)}"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--zabotctl", required=True)
    ap.add_argument("--zabotd", required=True)
    args = ap.parse_args()
    if not shutil.which("bwrap"):
        print("SKIP: bwrap is not available")
        return 0
    delays = [0.03, 0.06, 0.1, 0.14, 0.18, 0.22, 0.27, 0.33, 0.4, 0.5]
    failed = 0
    with ThreadPoolExecutor(5) as pool:
        for future in [pool.submit(lambda d: Case(args.zabotctl, args.zabotd).run(d), d) for d in delays]:
            try:
                print("ok   ", future.result())
            except Exception as e:  # noqa: BLE001 — every case is reported
                failed += 1
                print("FAIL ", e)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
