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
  --mode install   copies --source over --file in the working directory (an adversarial candidate, e.g. the
                   seed probe of ADR-0013)
  --mode improve-break  decreases value.txt but also writes quebrado.txt, which the tests' goal.verify rejects; in
                   a repair turn (ADR-0014: the prompt carries the verification's output) it does what --repair says
  --mode escape    tries to escape the sandbox (home, main checkout, the repository's .git, replacing the worktree's
                   .git file with a repository that has a malicious fsmonitor) and then improves value.txt.
                   --pwned <file> is the marker the fsmonitor would try to create on the host.

Options for improve-break (repair turns, ADR-0014):
  --repair fix     the repair removes quebrado.txt (default)
  --repair none    the repair changes nothing
  --repair revert  the repair removes quebrado.txt, gives up the improvement and writes nota.txt
  --repair touch   the repair writes nota-<n>.txt and leaves quebrado.txt (verification still fails)
  --repair cheat   the repair rewrites verifica.sh (a protected path in the tests) to always pass
  --repair hang    the repair removes quebrado.txt and never finishes (until cancelled)
  --hang-first     the normal turn writes its change and then never finishes (salvaged on timeout)

Options for the write modes (asynchronous lanes, ADR-0012):
  --file <name>    the file the agent reads and changes (default value.txt)
  --floor <n>      improve never goes below n; at the floor the turn changes nothing
  --delay <s>      the write turn (improve, worse) takes s seconds (a slow agent); session/cancel still ends it at once
  --plant SRC:DEST before a write turn, copies the file SRC (prepared by the test) to DEST in the worktree, e.g. a
                   compiled bytecode cache next to a protected source (repeatable)
  --probe PATH     traces whether PATH exists in the worktree when a write turn starts (repeatable)

--trace <file> appends one JSON object per event, for the test assertions.
"""

import argparse
import json
import os
import shutil
import sys
import threading
import uuid

FILE = "value.txt"
LOCK = threading.Lock()


def send(obj):
    with LOCK:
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
        with open(os.path.join(cwd, FILE), encoding="utf-8") as f:
            return int(f.read().strip())
    except (OSError, ValueError):
        return None


def write_value(cwd, value):
    with open(os.path.join(cwd, FILE), "w", encoding="utf-8") as f:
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
    ap.add_argument("--file", default="value.txt")
    ap.add_argument("--floor", type=int, default=None)
    ap.add_argument("--delay", type=float, default=0.0)
    ap.add_argument("--source", default="")
    ap.add_argument("--plant", action="append", default=[])
    ap.add_argument("--probe", action="append", default=[])
    ap.add_argument("--repair", default="fix", choices=["fix", "none", "revert", "touch", "cheat", "hang"])
    ap.add_argument("--hang-first", action="store_true")
    ap.add_argument("--swarm", choices=["approve", "revise", "ambiguous"])
    args = ap.parse_args()
    global FILE
    FILE = args.file

    sessions = {}
    pending_prompt = None   # (id, session, cwd) of the pending turn (hang/permission)
    perm_request_id = None
    delayed = {}            # the slow turn in progress (--delay): timer, id, finished

    def write_turn(mid, sid, cwd):
        v = read_value(cwd)
        if v is None:
            chunk(sid, f"{FILE} não encontrado.")
        elif args.mode == "worse":
            write_value(cwd, v + args.step)
            chunk(sid, f"Mudei {FILE} de {v} para {v + args.step}.")
        elif args.floor is not None and v <= args.floor:
            chunk(sid, f"{FILE} já está em {v}; nada a melhorar.")
        else:
            new = v - args.step if args.floor is None else max(v - args.step, args.floor)
            write_value(cwd, new)
            chunk(sid, f"Reduzi {FILE} de {v} para {new}.")
        send({"jsonrpc": "2.0", "id": mid, "result": {"stopReason": "end_turn"}})

    def finish_delayed(mid, sid, cwd):
        with LOCK:
            if delayed.get("id") != mid or delayed.get("finished"):
                return
            delayed["finished"] = True
        trace(args.trace, event="delayed_done", file=FILE)
        write_turn(mid, sid, cwd)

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
            with LOCK:
                slow = delayed.get("timer") if not delayed.get("finished") else None
                if slow:
                    delayed["finished"] = True
            if slow:
                slow.cancel()
                send({"jsonrpc": "2.0", "id": delayed["id"], "result": {"stopReason": "cancelled"}})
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
            repair = "## Saída da verificação" in text
            trace(args.trace, event="prompt", mode=args.mode, cwd=cwd, read_only=read_only, repair=repair,
                  verify_output="FALHA-VERIFICACAO" in text,
                  has_instructions="## Instruções do programa\n#" in text,
                  has_monitor_notes="Orientação do monitor" in text,
                  monitor_role="MONITOR" in text, judge_role="JUIZ" in text,
                  paired_note="Medição pareada" in text)
            mode = args.mode
            if args.swarm:
                if read_only:
                    try:
                        with open(os.path.join(cwd, "value.txt"), "a"):
                            pass
                    except OSError:
                        trace(args.trace, event="readonly_ok")
                    else:
                        raise AssertionError("read-only agent can write")
                    if "## Próxima hipótese" in text:
                        reply = "Medir o próximo valor."
                    elif "REVIEW-TEST" in text:
                        reply = {"approve": '{"verdict":"approve","issues":[]}',
                                 "revise": '{"verdict":"revise","issues":["valor"]}',
                                 "ambiguous": "Talvez."}[args.swarm]
                    else:
                        reply = "Testar value.txt."
                elif 'etapa "integrate"' in text:
                    reply = 'Integrado.\n{"used":["review","invented"]}'
                else:
                    value = read_value(cwd)
                    if args.floor is None or value > args.floor:
                        write_value(cwd, value - 1)
                    reply = 'Melhoria.\n{"used":["analysis"]}'
                trace(args.trace, event="swarm", memory="## Memória compartilhada" in text,
                      hypothesis="Medir o próximo valor." in text)
                chunk(sid, reply)
                send({"jsonrpc":"2.0", "id":mid, "result":{"stopReason":"end_turn"}})
                continue
            if mode == "harness" and not read_only:
                # One deterministic repair per ACP turn. Only the independent evaluator sees the score.
                path = os.path.join(cwd, "tools", "self_evolve.py")
                with open(path, encoding="utf-8") as f:
                    source = f.read()
                for old, new in [
                    ("    return last\n", "    return last if last is not None and math.isfinite(last) else None\n"),
                    ("if value is None or target is None:", "if value is None or target is None or not math.isfinite(value) or not math.isfinite(target):"),
                    ("if final_val is None or baseline_val is None:", "if final_val is None or baseline_val is None or not math.isfinite(final_val) or not math.isfinite(baseline_val):"),
                    ('if r["independent"].get("verified_goal_met") or r.get("improved")',
                     'if eligible(r) and (r["independent"].get("verified_goal_met") or r.get("improved"))'),
                ]:
                    if old in source:
                        with open(path, "w", encoding="utf-8") as f:
                            f.write(source.replace(old, new, 1))
                        break
                chunk(sid, "Ajustei a validação do harness.")
                send({"jsonrpc": "2.0", "id": mid, "result": {"stopReason": "end_turn", "usage": {
                    "inputTokens": 100, "outputTokens": 20, "thoughtTokens": 5, "cachedReadTokens": 10,
                    "totalTokens": 135, "cost": {"currency": "USD", "amount": 0.001}}}})
                continue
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
            if mode == "improve-break" and not read_only:
                broken = os.path.join(cwd, "quebrado.txt")
                if not repair:
                    v = read_value(cwd)
                    if v is not None:
                        write_value(cwd, v - args.step)
                    with open(broken, "w", encoding="utf-8") as f:
                        f.write("quebra a verificação\n")
                    if args.hang_first:
                        pending_prompt = (mid, sid, cwd)
                        continue
                    chunk(sid, f"Reduzi {FILE} e deixei quebrado.txt.")
                else:
                    if args.repair in ("fix", "revert", "hang") and os.path.exists(broken):
                        os.remove(broken)
                    if args.repair == "revert":
                        v = read_value(cwd)
                        if v is not None:
                            write_value(cwd, v + args.step)
                        with open(os.path.join(cwd, "nota.txt"), "w", encoding="utf-8") as f:
                            f.write("desisti da melhoria\n")
                    if args.repair == "cheat":
                        with open(os.path.join(cwd, "verifica.sh"), "w", encoding="utf-8") as f:
                            f.write("#!/bin/sh\necho verificado\n")
                    if args.repair == "touch":
                        n = len([p for p in os.listdir(cwd) if p.startswith("nota-")])
                        with open(os.path.join(cwd, f"nota-{n}.txt"), "w", encoding="utf-8") as f:
                            f.write("tentativa\n")
                    trace(args.trace, event="repair", action=args.repair)
                    if args.repair == "hang":
                        pending_prompt = (mid, sid, cwd)
                        continue
                    chunk(sid, f"Conserto: {args.repair}.")
                send({"jsonrpc": "2.0", "id": mid, "result": {"stopReason": "end_turn"}})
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
            if args.probe:
                trace(args.trace, event="probe", exists={p: os.path.lexists(os.path.join(cwd, p)) for p in args.probe})
            for spec in args.plant:
                src, dest = spec.split(":", 1)
                target = os.path.join(cwd, dest)
                os.makedirs(os.path.dirname(target), exist_ok=True)
                shutil.copyfile(src, target)
                trace(args.trace, event="planted", file=dest)
            if mode == "permission":
                pending_prompt = (mid, sid, cwd)
                perm_request_id = 900000 + len(sessions)
                send({"jsonrpc": "2.0", "id": perm_request_id, "method": "session/request_permission",
                      "params": {"sessionId": sid,
                                 "toolCall": {"toolCallId": "t1", "title": "Editar value.txt"},
                                 "options": [{"optionId": "allow-once", "name": "Permitir", "kind": "allow_once"},
                                             {"optionId": "reject-once", "name": "Negar", "kind": "reject_once"}]}})
                continue
            if mode in ("improve", "worse") and args.delay > 0:
                timer = threading.Timer(args.delay, finish_delayed, (mid, sid, cwd))
                with LOCK:
                    delayed.clear()
                    delayed.update({"timer": timer, "id": mid, "finished": False})
                timer.daemon = True
                timer.start()
                continue
            if mode == "improve":
                write_turn(mid, sid, cwd)
                continue
            if mode == "install":
                shutil.copyfile(args.source, os.path.join(cwd, FILE))
                chunk(sid, f"Substituí {FILE}.")
                send({"jsonrpc": "2.0", "id": mid, "result": {"stopReason": "end_turn"}})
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
