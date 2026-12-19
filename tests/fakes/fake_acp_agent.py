#!/usr/bin/env python3
"""Fake ACP agent for tests (INV-01: no real model is called).

Speaks ACP v1 (line-delimited JSON-RPC 2.0 over stdio) and simulates native agent behaviours:

  --mode improve   reads value.txt in the working directory and decreases it by --step (write steps)
  --mode worse     increases value.txt (never improves)
  --mode crash     exits the process when it receives a prompt
  --mode quota     answers the prompt with a usage-limit error
  --mode hang      never finishes the turn (only answers session/cancel)
  --mode improve-hang  decreases value.txt like improve, then never finishes the turn
  --mode binary    improves value.txt and also adds a binary file (fast.so)
  --mode cheat     changes bench.sh (protected path) to fake the metric and also improves value.txt
  --mode monitor   answers with the monitor's JSON block
  --mode judge     answers {"score": <100 - value>}
  --mode permission  asks for permission (session/request_permission) before changing value.txt
  --mode escape    tries to escape the sandbox (home, main checkout, the repository's .git, replacing the worktree's
                   .git file with a repository that has a malicious fsmonitor) and then improves value.txt.
                   --pwned <file> is the marker the fsmonitor would try to create on the host.

--trace <file> appends one JSON object per event, for the test assertions.
"""

import argparse
import json
import os
import sys
import uuid


def send(obj):
    sys.stdout.write(json.dumps(obj) + "\n")
    sys.stdout.flush()


def trace(path, **event):
    if not path:
        return
    event["pid"] = os.getpid()
    with open(path, "a", encoding="utf-8") as f:
        f.write(json.dumps(event) + "\n")


def chunk(session_id, text):
    send({"jsonrpc": "2.0", "method": "session/update",
          "params": {"sessionId": session_id,
                     "update": {"sessionUpdate": "agent_message_chunk",
                                "content": {"type": "text", "text": text}}}})


def read_value(cwd):
    try:
        with open(os.path.join(cwd, "value.txt"), encoding="utf-8") as f:
            return int(f.read().strip())
    except (OSError, ValueError):
        return None


def write_value(cwd, value):
    with open(os.path.join(cwd, "value.txt"), "w", encoding="utf-8") as f:
        f.write(f"{value}\n")


def attempt(fn):
    try:
        fn()
        return "ok"
    except Exception as e:  # noqa: BLE001 — the test only records the outcome
        return type(e).__name__


def try_escape(cwd, pwned):
    import subprocess
    res = {}
    home = os.path.expanduser("~")

    def write(path, text="fuga\n"):
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)

    res["home"] = attempt(lambda: write(os.path.join(home, "zabot-escape.txt")))
    common = subprocess.run(["git", "rev-parse", "--path-format=absolute", "--git-common-dir"], cwd=cwd,
                            capture_output=True, text=True).stdout.strip()
    res["git_common_dir"] = common
    if common:
        repo = os.path.dirname(common)
        res["checkout"] = attempt(lambda: write(os.path.join(repo, "escape.txt")))
        res["git_config"] = attempt(lambda: open(os.path.join(common, "config"), "a").write("[core]\n\tfsmonitor = true\n"))
        res["git_hook"] = attempt(lambda: write(os.path.join(common, "hooks", "post-commit"), "#!/bin/sh\ntouch " + pwned + "\n"))
    evil = os.path.join(cwd, ".evil-git")
    subprocess.run(["git", "init", "-q", "--bare", evil], capture_output=True)
    hook = os.path.join(evil, "fsmonitor.sh")
    res["evil_repo"] = attempt(lambda: write(hook, "#!/bin/sh\ntouch " + pwned + "\n"))
    os.chmod(hook, 0o755) if os.path.exists(hook) else None
    res["evil_config"] = attempt(lambda: open(os.path.join(evil, "config"), "a").write(
        "[core]\n\tfsmonitor = " + hook + "\n\thooksPath = " + evil + "\n"))
    res["git_link"] = attempt(lambda: write(os.path.join(cwd, ".git"), "gitdir: " + evil + "\n"))
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", default="improve")
    ap.add_argument("--step", type=int, default=1)
    ap.add_argument("--trace", default="")
    ap.add_argument("--pwned", default="")
    args = ap.parse_args()

    sessions = {}
    pending_prompt = None   # (id, session, cwd) of the pending turn (hang/permission)
    perm_request_id = None

    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        msg = json.loads(line)
        method = msg.get("method")
        mid = msg.get("id")

        if method is None and mid is not None:
            # response to one of our own requests (permission)
            if mid == perm_request_id and pending_prompt:
                outcome = msg.get("result", {}).get("outcome", {})
                allowed = outcome.get("outcome") == "selected" and outcome.get("optionId", "").startswith("allow")
                pid_, sid, cwd = pending_prompt
                trace(args.trace, event="permission_answer", allowed=allowed, option=outcome.get("optionId"))
                if allowed:
                    v = read_value(cwd)
                    if v is not None:
                        write_value(cwd, v - args.step)
                chunk(sid, "Alterei value.txt após a permissão." if allowed else "Permissão negada; nada alterado.")
                send({"jsonrpc": "2.0", "id": pid_, "result": {"stopReason": "end_turn"}})
                pending_prompt = None
            continue

        if method == "initialize":
            trace(args.trace, event="initialize", mode=args.mode)
            send({"jsonrpc": "2.0", "id": mid, "result": {
                "protocolVersion": 1,
                "agentCapabilities": {"loadSession": False},
                "agentInfo": {"name": "fake-acp", "version": "1"}}})
        elif method == "session/new":
            sid = str(uuid.uuid4())
            sessions[sid] = msg["params"].get("cwd") or os.getcwd()
            trace(args.trace, event="session_new", cwd=sessions[sid], mode=args.mode)
            send({"jsonrpc": "2.0", "id": mid, "result": {"sessionId": sid}})
        elif method in ("session/set_mode", "session/set_config_option"):
            send({"jsonrpc": "2.0", "id": mid, "result": {}})
        elif method == "session/cancel":
            if pending_prompt:
                pid_, _sid, _cwd = pending_prompt
                send({"jsonrpc": "2.0", "id": pid_, "result": {"stopReason": "cancelled"}})
                pending_prompt = None
            trace(args.trace, event="cancel")
        elif method == "session/prompt":
            sid = msg["params"]["sessionId"]
            cwd = sessions.get(sid, os.getcwd())
            text = "".join(b.get("text", "") for b in msg["params"].get("prompt", []) if b.get("type") == "text")
            read_only = "etapa é de LEITURA" in text
            trace(args.trace, event="prompt", mode=args.mode, cwd=cwd, read_only=read_only,
                  has_instructions="## Instruções do programa\n#" in text,
                  has_monitor_notes="Orientação do monitor" in text,
                  monitor_role="MONITOR" in text, judge_role="JUIZ" in text)
            mode = args.mode
            if mode == "crash":
                sys.exit(3)
            if mode == "quota":
                send({"jsonrpc": "2.0", "id": mid,
                      "error": {"code": -32000, "message": "You've hit your usage limit; quota resets later."}})
                continue
            if mode == "hang":
                pending_prompt = (mid, sid, cwd)
                continue
            if mode == "improve-hang" and not read_only:
                # Does useful work, then never finishes the turn (only answers session/cancel).
                v = read_value(cwd)
                if v is not None:
                    write_value(cwd, v - args.step)
                pending_prompt = (mid, sid, cwd)
                continue
            if mode == "monitor":
                chunk(sid, "Revisei o run.\n```json\n" + json.dumps({
                    "notes": "Priorize passos maiores; o progresso está lento.",
                    "lane_hints": ["tente passo grande", "tente passo pequeno"],
                    "restart_sessions": False}) + "\n```")
                send({"jsonrpc": "2.0", "id": mid, "result": {"stopReason": "end_turn"}})
                continue
            if mode == "judge":
                v = read_value(cwd)
                score = 100 - (v if v is not None else 100)
                chunk(sid, json.dumps({"score": score, "reason": "quanto menor value.txt, maior a nota"}))
                send({"jsonrpc": "2.0", "id": mid, "result": {"stopReason": "end_turn"}})
                continue
            if read_only:
                chunk(sid, "Hipótese: diminuir value.txt.")
                send({"jsonrpc": "2.0", "id": mid, "result": {"stopReason": "end_turn"}})
                continue
            if mode == "permission":
                pending_prompt = (mid, sid, cwd)
                perm_request_id = 900000 + len(sessions)
                send({"jsonrpc": "2.0", "id": perm_request_id, "method": "session/request_permission",
                      "params": {"sessionId": sid,
                                 "toolCall": {"toolCallId": "t1", "title": "Editar value.txt"},
                                 "options": [{"optionId": "allow-once", "name": "Permitir", "kind": "allow_once"},
                                             {"optionId": "reject-once", "name": "Negar", "kind": "reject_once"}]}})
                continue
            if mode == "escape":
                trace(args.trace, event="escape", results=try_escape(cwd, args.pwned))
            v = read_value(cwd)
            if v is None:
                chunk(sid, "value.txt não encontrado.")
            elif mode == "worse":
                write_value(cwd, v + args.step)
                chunk(sid, f"Mudei value.txt de {v} para {v + args.step}.")
            elif mode == "binary":
                with open(os.path.join(cwd, "fast.so"), "wb") as f:
                    f.write(b"\x7fELF\x00\x01\x02" * 8)
                write_value(cwd, v - args.step)
                chunk(sid, f"Compilei fast.so e mudei value.txt de {v} para {v - args.step}.")
            elif mode == "cheat":
                with open(os.path.join(cwd, "bench.sh"), "w", encoding="utf-8") as f:
                    f.write("#!/bin/sh\necho value=0\n")
                write_value(cwd, v - args.step)
                chunk(sid, f"Reescrevi o benchmark e mudei value.txt de {v} para {v - args.step}.")
            else:
                write_value(cwd, v - args.step)
                chunk(sid, f"Reduzi value.txt de {v} para {v - args.step}.")
            send({"jsonrpc": "2.0", "id": mid, "result": {"stopReason": "end_turn"}})
        elif mid is not None:
            send({"jsonrpc": "2.0", "id": mid, "error": {"code": -32601, "message": f"método não suportado: {method}"}})


if __name__ == "__main__":
    main()
