#!/usr/bin/env python3
"""End-to-end tests for zabot-sandbox, zabotd (core.sock RPC), and enterprise zabotctl commands."""

import argparse
import json
import os
import socket
import stat
import subprocess
import sys
import tempfile
import time


def rpc_call(sock_path: str, req_id: int, method: str, params: dict | None = None) -> dict:
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
        s.settimeout(5.0)
        s.connect(sock_path)
        payload = {"jsonrpc": "2.0", "id": req_id, "method": method, "params": params or {}}
        s.sendall((json.dumps(payload) + "\n").encode("utf-8"))
        buf = b""
        while b"\n" not in buf:
            chunk = s.recv(4096)
            if not chunk:
                break
            buf += chunk
        line = buf.split(b"\n", 1)[0]
        return json.loads(line.decode("utf-8"))


def wait_for_socket(sock_path: str, timeout: float = 5.0) -> None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if os.path.exists(sock_path):
            try:
                resp = rpc_call(sock_path, 0, "core/ping")
                if resp.get("result", {}).get("pong"):
                    return
            except OSError:
                pass
        time.sleep(0.05)
    raise AssertionError(f"zabotd socket did not become ready: {sock_path}")


def test_sandbox(sandbox_bin: str) -> None:
    res = subprocess.run([sandbox_bin, "--self-test", "--lang", "en"], capture_output=True, text=True, check=True)
    report = json.loads(res.stdout.strip())
    assert report["no_new_privs"] is True, report
    assert report["seccomp_applied"] is True, report
    print(f"[ok] sandbox self-test: {report}")

    # Test Landlock filesystem denial (if kernel supports it).
    if report["landlock_applied"]:
        with tempfile.TemporaryDirectory() as allowed, tempfile.TemporaryDirectory() as forbidden:
            target_bad = os.path.join(forbidden, "escape.txt")
            target_ok = os.path.join(allowed, "inside.txt")
            base_args = [
                sandbox_bin,
                "--ro", "/usr", "--ro", "/lib", "--ro", "/lib64", "--ro", "/bin",
                "--ro", "/sbin", "--ro", "/etc", "--ro", "/proc", "--ro", "/dev",
                "--rw", allowed,
                "--", "/bin/sh", "-c",
            ]
            ok_run = subprocess.run(base_args + [f"echo ok > {target_ok}"], capture_output=True, text=True)
            assert ok_run.returncode == 0, ok_run.stderr
            bad_run = subprocess.run(base_args + [f"echo bad > {target_bad}"], capture_output=True, text=True)
            assert bad_run.returncode != 0, "Landlock allowed writing outside --rw!"
            assert not os.path.exists(target_bad)
            print("[ok] sandbox Landlock write restriction verified")

    # Test seccomp ptrace block.
    py_ptrace = (
        "import ctypes, os, sys; libc = ctypes.CDLL('libc.so.6', use_errno=True); "
        "rc = libc.ptrace(0, 0, 0, 0); err = ctypes.get_errno(); "
        "print(f'rc={rc} errno={err}'); sys.exit(0 if err == 1 else 2)"
    )
    sec_run = subprocess.run(
        [sandbox_bin, "--no-landlock", "--", sys.executable, "-c", py_ptrace],
        capture_output=True, text=True,
    )
    assert sec_run.returncode == 0, f"seccomp did not return EPERM for ptrace: {sec_run.stdout} {sec_run.stderr}"
    print(f"[ok] sandbox seccomp ptrace blocked: {sec_run.stdout.strip()}")


def test_daemon_and_cli(zabotctl: str, zabotd: str) -> None:
    with tempfile.TemporaryDirectory() as tmp:
        data_dir = os.path.join(tmp, "data")
        sock_dir = os.path.join(tmp, "run")
        sock_path = os.path.join(sock_dir, "core.sock")
        managed_dir = os.path.join(tmp, "managed")
        os.makedirs(managed_dir, exist_ok=True)
        with open(os.path.join(managed_dir, "00.toml"), "w", encoding="utf-8") as f:
            f.write('[locks]\n"net.connect" = "deny"\n')

        env = os.environ.copy()
        env["ZABOT_DATA_DIR"] = data_dir
        env["ZABOT_ALLOW_PLAINTEXT_VAULT"] = "1"

        proc = subprocess.Popen(
            [zabotd, "--data-dir", data_dir, "--socket", sock_path, "--managed-policy-dir", managed_dir, "--lang", "pt"],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env,
        )
        try:
            wait_for_socket(sock_path)
            dir_mode = stat.S_IMODE(os.stat(sock_dir).st_mode)
            sock_mode = stat.S_IMODE(os.stat(sock_path).st_mode)
            assert dir_mode == 0o700, oct(dir_mode)
            assert sock_mode == 0o600, oct(sock_mode)
            print("[ok] zabotd started with 0700 dir / 0600 socket")

            # Protocol mismatch returns -32050.
            bad = rpc_call(sock_path, 1, "core/hello", {"protocol_major": 99})
            assert bad["error"]["code"] == -32050, bad

            # Switch language to EN and verify.
            hi = rpc_call(sock_path, 2, "core/hello", {"protocol_major": 1, "lang": "en"})
            assert hi["result"]["lang"] == "en", hi

            # Policy check (managed lock + default git.push ask).
            p_net = rpc_call(sock_path, 3, "policy/check", {"action": "net.connect", "target": "evil.example"})
            assert p_net["result"]["effect"] == "deny", p_net
            p_push = rpc_call(sock_path, 4, "policy/check", {"action": "git.push", "target": "origin/main"})
            assert p_push["result"]["effect"] == "ask", p_push

            # Append events and catch up via seq reconnect.
            e1 = rpc_call(sock_path, 5, "events/append", {"type": "test.a", "stream_id": "s1", "payload": {"k": 1}})
            seq1 = e1["result"]["seq"]
            e2 = rpc_call(sock_path, 6, "events/append", {"type": "test.b", "stream_id": "s1", "payload": {"k": 2}})
            seq2 = e2["result"]["seq"]
            assert seq2 > seq1
            sub = rpc_call(sock_path, 7, "events/subscribe", {"after_seq": seq1, "limit": 50})
            seqs = [ev["seq"] for ev in sub["result"]["events"]]
            assert seq2 in seqs and seq1 not in seqs, seqs

            # Audit verify via RPC and CLI (PT & EN).
            av = rpc_call(sock_path, 8, "audit/verify")
            assert av["result"]["ok"] is True, av

            # Drain mode blocks new event appends with -32060.
            dr = rpc_call(sock_path, 9, "core/drain", {"enable": True})
            assert dr["result"]["draining"] is True, dr
            blocked = rpc_call(sock_path, 10, "events/append", {"type": "test.c", "stream_id": "s1"})
            assert blocked["error"]["code"] == -32060, blocked

            # CLI daemon ping / audit verify / backup / restore / secret / policy / i18n.
            ping = subprocess.run([zabotctl, "--lang", "en", "daemon", "ping", "--socket", sock_path],
                                  capture_output=True, text=True, env=env, check=True)
            assert '"pong":true' in ping.stdout, ping.stdout

            aud_en = subprocess.run([zabotctl, "--lang", "en", "audit", "verify"],
                                    capture_output=True, text=True, env=env, check=True)
            assert "Audit chain intact" in aud_en.stdout, aud_en.stdout

            aud_pt = subprocess.run([zabotctl, "--lang", "pt", "audit", "verify"],
                                    capture_output=True, text=True, env=env, check=True)
            assert "íntegra" in aud_pt.stdout, aud_pt.stdout

            backup_path = os.path.join(tmp, "snap.db")
            subprocess.run([zabotctl, "--lang", "en", "backup", backup_path], env=env, check=True, capture_output=True)
            assert os.path.exists(backup_path)
            restore_dest = os.path.join(tmp, "restored.db")
            subprocess.run([zabotctl, "--lang", "en", "restore", backup_path, "--dest", restore_dest],
                           env=env, check=True, capture_output=True)
            assert os.path.exists(restore_dest)

            subprocess.run([zabotctl, "--lang", "en", "secret", "set", "api_tok", "sk-1234567890abcdef1234"],
                           env=env, check=True, capture_output=True)
            s_get = subprocess.run([zabotctl, "--lang", "en", "secret", "get", "api_tok"],
                                   env=env, check=True, capture_output=True, text=True)
            assert s_get.stdout.strip() == "sk-1234567890abcdef1234"

            sb_out = subprocess.run([zabotctl, "--lang", "en", "sandbox-test"],
                                    env=env, check=True, capture_output=True, text=True)
            assert json.loads(sb_out.stdout)["seccomp_applied"] is True

            # Clean RPC shutdown.
            shut = rpc_call(sock_path, 11, "core/shutdown")
            assert shut["result"]["stopping"] is True
            proc.wait(timeout=5.0)
            assert proc.returncode == 0, f"zabotd exit={proc.returncode}"
            print("[ok] zabotd RPC + zabotctl enterprise commands verified")
        finally:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=5.0)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--zabotctl", required=True)
    parser.add_argument("--zabotd", required=True)
    parser.add_argument("--zabot-sandbox", required=True)
    args = parser.parse_args()

    test_sandbox(args.zabot_sandbox)
    test_daemon_and_cli(args.zabotctl, args.zabotd)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
