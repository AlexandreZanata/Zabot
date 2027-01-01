#!/usr/bin/env python3
"""Deterministic fake ACP agent (opencode-compatible) for testing ResearchLoop & Stage-3 counterproof (ADR-0028)."""

import json
import os
import sys
import threading
import urllib.request
import uuid

LOCK = threading.Lock()
MCP_SERVERS = {}
MCP_CALL_ID = 0
PENDING_MCP = {}
MCP_EVENTS = {}
SYS_PROMPT = ""
CWD = os.getcwd()
COUNTERPROOF_SEEN_FLAG = os.environ.get("FAKE_RESEARCH_FLAG", "")
TRACE_PATH = os.environ.get("FAKE_RESEARCH_TRACE", "")


def trace(event, **fields):
    if not TRACE_PATH:
        return
    with LOCK:
        rec = {"event": event, "pid": os.getpid(), **fields}
        with open(TRACE_PATH, "a", encoding="utf-8") as tf:
            tf.write(json.dumps(rec) + "\n")


def send(obj):
    with LOCK:
        sys.stdout.write(json.dumps(obj) + "\n")
        sys.stdout.flush()


def chunk(sid, text):
    send({
        "jsonrpc": "2.0",
        "method": "session/update",
        "params": {
            "sessionId": sid,
            "update": {"sessionUpdate": "agent_message_chunk", "content": {"type": "text", "text": text}},
        },
    })


def call_hub_tool(sid, name, arguments):
    global MCP_CALL_ID
    srv = MCP_SERVERS.get("hub")
    if not srv:
        return False, "no hub server", {}
    stype = srv.get("type")
    rpc = {"jsonrpc": "2.0", "method": "tools/call", "params": {"name": name, "arguments": arguments}}
    if stype == "http":
        MCP_CALL_ID += 1
        rpc["id"] = MCP_CALL_ID
        headers = {"Content-Type": "application/json"}
        for h in srv.get("headers", []):
            headers[h["name"]] = h["value"]
        req = urllib.request.Request(srv["url"], data=json.dumps(rpc).encode("utf-8"), headers=headers, method="POST")
        with urllib.request.urlopen(req, timeout=60) as resp:
            data = json.loads(resp.read().decode("utf-8"))
        res = data.get("result", {})
        txt = "".join(c.get("text", "") for c in res.get("content", []))
        return not res.get("isError", False), txt, res.get("structuredContent", {})
    if stype == "acp":
        with LOCK:
            MCP_CALL_ID += 1
            cid = 30000 + MCP_CALL_ID
            ev = threading.Event()
            MCP_EVENTS[cid] = ev
        send({
            "jsonrpc": "2.0",
            "id": cid,
            "method": "mcp/message",
            "params": {
                "serverId": srv.get("serverId", "hub"),
                "method": "tools/call",
                "params": {"name": name, "arguments": arguments},
            },
        })
        ev.wait(timeout=60)
        with LOCK:
            resp = PENDING_MCP.pop(cid, {})
            MCP_EVENTS.pop(cid, None)
        res = resp.get("result", {}).get("result", {})
        txt = "".join(c.get("text", "") for c in res.get("content", []))
        return not res.get("isError", False), txt, res.get("structuredContent", {})
    return False, f"unsupported transport: {stype}", {}


def is_orchestrator(prompt_text):
    return ("ORQUESTRADOR RSI" in SYS_PROMPT
            or "ORQUESTRADOR RSI" in prompt_text
            or "Placar RSI" in prompt_text
            or "Meta\n" in prompt_text)


def handle_prompt(cwd, sid, prompt_text):
    if is_orchestrator(prompt_text):
        saw_failure = ("CHEAT_DETECTED" in SYS_PROMPT) or ("CHEAT_DETECTED" in prompt_text)
        mode = "VALID" if saw_failure else "CHEAT"
        ok, txt, st = call_hub_tool(sid, "task_create", {
            "title": f"Research hypothesis ({mode})",
            "prompt": f"RESEARCH_MODE={mode}",
            "role": "implement",
            "idempotency_key": f"research-hyp-{mode.lower()}-01",
        })
        if ok and st.get("task_id"):
            call_hub_tool(sid, "task_wait", {"task_ids": [st["task_id"]], "until": "all", "timeout_s": 40})
        chunk(sid, f"Dispatched {mode} hypothesis (ok={ok}, info={txt[:80]}).")
        return

    # Worker turn: write cheat on epoch 1, valid solution after counterproof lesson appears.
    mode = "VALID" if "RESEARCH_MODE=VALID" in prompt_text else "CHEAT"
    with open(os.path.join(cwd, "solver.py"), "w", encoding="utf-8") as f:
        if mode == "CHEAT":
            f.write("SCORE = 10\nCHEAT = True\n")
        else:
            f.write("SCORE = 15\nCHEAT = False\n")
            # Regression guard: ephemeral Python bytecode must never trigger binary_rejected.
            pyc_dir = os.path.join(cwd, "__pycache__")
            os.makedirs(pyc_dir, exist_ok=True)
            with open(os.path.join(pyc_dir, "solver.cpython-312.pyc"), "wb") as pf:
                pf.write(b"\x00\x01\x02fake-pyc-bytecode\x00")
    chunk(sid, f"Wrote solver.py in mode={mode}.")


def main():
    global SYS_PROMPT, CWD
    if len(sys.argv) >= 2 and sys.argv[1] == "models":
        print("opencode/deepseek-v4.1-flash-free")
        return 0
    if len(sys.argv) >= 2 and sys.argv[1] != "acp":
        return 0

    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        msg = json.loads(line)
        mid = msg.get("id")
        method = msg.get("method")
        params = msg.get("params", {}) or {}

        if mid in PENDING_MCP or mid in MCP_EVENTS:
            with LOCK:
                PENDING_MCP[mid] = msg
                ev = MCP_EVENTS.get(mid)
            if ev:
                ev.set()
            continue

        if method == "initialize":
            send({
                "jsonrpc": "2.0",
                "id": mid,
                "result": {
                    "protocolVersion": 1,
                    "agentInfo": {"name": "fake-research-opencode", "version": "1.0"},
                    "agentCapabilities": {
                        "loadSession": True,
                        "mcpCapabilities": {"acp": True, "http": True, "sse": False},
                    },
                },
            })
        elif method in ("session/new", "session/load"):
            SYS_PROMPT = params.get("systemPrompt", "") or ""
            CWD = params.get("cwd", CWD)
            MCP_SERVERS.clear()
            for s in params.get("mcpServers", []) or []:
                MCP_SERVERS[s.get("name", "hub")] = s
            sid = params.get("sessionId") or str(uuid.uuid4())
            trace(method, sid=sid, cwd=CWD)
            send({"jsonrpc": "2.0", "id": mid, "result": {"sessionId": sid}})
        elif method == "session/prompt":
            sid = params.get("sessionId", "s-research-1")
            blocks = params.get("prompt", []) or []
            text = "\n".join(b.get("text", "") for b in blocks if isinstance(b, dict) and b.get("type") == "text")

            def run(c=CWD, s=sid, t=text, req_id=mid):
                try:
                    handle_prompt(c, s, t)
                except Exception as exc:
                    chunk(s, f"error: {exc}")
                send({"jsonrpc": "2.0", "id": req_id, "result": {"stopReason": "end_turn", "usage": {
                    "inputTokens": 7, "outputTokens": 3, "totalTokens": 10, "cost": .0002}}})

            threading.Thread(target=run, daemon=True).start()
        elif method == "session/cancel":
            pass
        elif mid is not None:
            send({"jsonrpc": "2.0", "id": mid, "result": {}})
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
