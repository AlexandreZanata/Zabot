#!/usr/bin/env python3
"""Fake ACP agents for testing OrchestratorEngine and `zabotctl acp` (INV-01).

Supports all 3 HubServer MCP transports:
  --transport acp    (MCP-over-ACP via mcp/message)
  --transport http   (loopback HTTP POST /mcp with Bearer token)
  --transport stdio  (spawns the stdio mcpServer command, i.e. `zabotctl hub-bridge`)

Roles:
  --role orchestrator  Decomposes goal into 2 parallel write tasks + 1 cross-vendor review task,
                       writes/reads the board, stores/fetches an artifact, waits via task_wait,
                       checks task_result, checks goal_status, and returns a final summary.
  --role worker        Writes --file with --content (or fails verify once if --break-first).
  --role reviewer      Reads context and returns a concise review message.
"""

import argparse
import json
import os
import subprocess
import sys
import threading
import urllib.request
import uuid

LOCK = threading.Lock()
ARGS = None
MCP_SERVERS = {}
MCP_CALL_ID = 0
PENDING_MCP = {}
MCP_EVENTS = {}
SESSION_TARGETS = {}


def send(obj):
    with LOCK:
        sys.stdout.write(json.dumps(obj) + "\n")
        sys.stdout.flush()


def chunk(sid, text):
    send({"jsonrpc": "2.0", "method": "session/update",
          "params": {"sessionId": sid, "update": {"sessionUpdate": "agent_message_chunk",
                                                  "content": {"type": "text", "text": text}}}})


def call_hub_tool(sid, name, arguments):
    global MCP_CALL_ID
    srv = MCP_SERVERS.get("hub")
    if not srv:
        return False, "no hub server attached", {}
    stype = srv.get("type")
    rpc = {"jsonrpc": "2.0", "method": "tools/call", "params": {"name": name, "arguments": arguments}}
    if stype == "http":
        MCP_CALL_ID += 1
        rpc["id"] = MCP_CALL_ID
        headers = {"Content-Type": "application/json"}
        for h in srv.get("headers", []):
            headers[h["name"]] = h["value"]
        req = urllib.request.Request(srv["url"], data=json.dumps(rpc).encode("utf-8"), headers=headers, method="POST")
        with urllib.request.urlopen(req, timeout=65) as resp:
            data = json.loads(resp.read().decode("utf-8"))
        res = data.get("result", {})
        txt = "".join(c.get("text", "") for c in res.get("content", []))
        return not res.get("isError", False), txt, res.get("structuredContent", {})
    if stype == "stdio":
        env = dict(os.environ)
        for kv in srv.get("env", []):
            env[kv["name"]] = kv["value"]
        MCP_CALL_ID += 1
        rpc["id"] = MCP_CALL_ID
        proc = subprocess.Popen([srv["command"], *srv.get("args", [])], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, text=True, env=env)
        proc.stdin.write(json.dumps(rpc) + "\n")
        proc.stdin.flush()
        line = proc.stdout.readline()
        proc.stdin.close()
        proc.wait(timeout=10)
        data = json.loads(line) if line else {}
        if "result" not in data:
            return False, str(data.get("error", "empty bridge response")), {}
        res = data.get("result", {})
        txt = "".join(c.get("text", "") for c in res.get("content", []))
        return not res.get("isError", False), txt, res.get("structuredContent", {})
    if stype == "acp":
        with LOCK:
            MCP_CALL_ID += 1
            cid = 10000 + MCP_CALL_ID
            ev = threading.Event()
            MCP_EVENTS[cid] = ev
        send({"jsonrpc": "2.0", "id": cid, "method": "mcp/message",
              "params": {"serverId": srv.get("serverId", "hub"), "method": "tools/call",
                         "params": {"name": name, "arguments": arguments}}})
        ev.wait(timeout=65)
        with LOCK:
            resp = PENDING_MCP.pop(cid, {})
            MCP_EVENTS.pop(cid, None)
        res = resp.get("result", {}).get("result", {})
        txt = "".join(c.get("text", "") for c in res.get("content", []))
        return not res.get("isError", False), txt, res.get("structuredContent", {})
    return False, f"unsupported transport: {stype}", {}


def handle_orchestrator(sid, prompt_text):
    if "Atualização do grafo" in prompt_text:
        chunk(sid, "Plano revisado e concluído com sucesso.")
        return
    if ARGS.conflict:
        ok1, _, s1 = call_hub_tool(sid, "task_create", {
            "title": "Editar shared.txt A", "prompt": "Alterar shared.txt", "role": "implement",
            "idempotency_key": "orch-conflict-a1"})
        ok2, _, s2 = call_hub_tool(sid, "task_create", {
            "title": "Editar shared.txt B", "prompt": "Alterar shared.txt", "role": "implement",
            "idempotency_key": "orch-conflict-b1"})
        if not (ok1 and ok2):
            chunk(sid, "Falha ao criar tarefas.")
            return
        t1, t2 = s1["task_id"], s2["task_id"]
        call_hub_tool(sid, "task_wait", {"task_ids": [t1, t2], "until": "all", "timeout_s": 40})
        _, txt1, r1 = call_hub_tool(sid, "task_result", {"task_id": t1})
        _, txt2, r2 = call_hub_tool(sid, "task_result", {"task_id": t2})
        chunk(sid, f"Conflito verificado: {r1.get('status')} / {r2.get('status')} ({txt1[:60]} | {txt2[:60]})")
        return

    call_hub_tool(sid, "board_write", {"key": "plan", "text": "duas tarefas paralelas + revisão", "expected_version": 0})
    ok_a, _, sa = call_hub_tool(sid, "artifact_put", {"text": "especificacao-grafo", "description": "spec"})
    if ok_a:
        call_hub_tool(sid, "artifact_get", {"artifact_id": sa["artifact_id"], "max_bytes": 128})
    call_hub_tool(sid, "agents_available", {"role": "implement"})
    call_hub_tool(sid, "goal_status", {})

    ok1, _, s1 = call_hub_tool(sid, "task_create", {
        "title": "Criar modulo alpha", "prompt": "Escrever alpha.txt", "role": "implement",
        "idempotency_key": "orch-alpha-001"})
    # Verify idempotency dedupe on duplicate call
    _, _, s1_dup = call_hub_tool(sid, "task_create", {
        "title": "Criar modulo alpha", "prompt": "Escrever alpha.txt", "role": "implement",
        "idempotency_key": "orch-alpha-001"})
    assert s1_dup.get("task_id") == s1.get("task_id"), "idempotency broken"

    ok2, _, s2 = call_hub_tool(sid, "task_create", {
        "title": "Criar modulo beta", "prompt": "Escrever beta.txt", "role": "implement",
        "idempotency_key": "orch-beta-001"})
    if not (ok1 and ok2):
        chunk(sid, "Erro ao criar tarefas paralelas.")
        return
    t1, t2 = s1["task_id"], s2["task_id"]
    ok3, _, s3 = call_hub_tool(sid, "task_create", {
        "title": "Revisar modulos", "prompt": "Revisar alpha e beta", "role": "review",
        "depends_on": [t1, t2], "idempotency_key": "orch-review-001"})
    ids = [t1, t2] + ([s3["task_id"]] if ok3 else [])
    call_hub_tool(sid, "task_wait", {"task_ids": ids, "until": "all", "timeout_s": 50})
    _, _, res = call_hub_tool(sid, "task_result", {"task_id": s3["task_id"]}) if ok3 else (False, "", {})
    _, _, brd = call_hub_tool(sid, "board_read", {"keys": ["plan"]})
    chunk(sid, f"Grafo concluído: {t1}, {t2}, review={res.get('status')}, board={len(brd.get('entries', []))}")


def handle_worker(cwd, sid, prompt_text):
    target = ARGS.file
    if not target:
        if sid in SESSION_TARGETS:
            target = SESSION_TARGETS[sid]
        else:
            # Ignore the prepended system prompt (which mentions the global goal).
            body = prompt_text.split("\n---\n")[-1].lower()
            target = "alpha.txt" if "alpha" in body else ("beta.txt" if "beta" in body else "shared.txt")
            SESSION_TARGETS[sid] = target
    path = os.path.join(cwd, target)
    if ARGS.break_first and "A verificação" not in prompt_text:
        with open(path, "w", encoding="utf-8") as f:
            f.write("BROKEN\n")
        chunk(sid, f"Escrito com falha proposital em {target}.")
        return
    with open(path, "w", encoding="utf-8") as f:
        f.write(ARGS.content or f"ok:{target}:{os.path.basename(cwd)}\n")
    chunk(sid, f"Concluído {target} em {os.path.basename(cwd)}.")


def handle_prompt(msg, cwd):
    rid = msg["id"]
    sid = msg["params"]["sessionId"]
    blocks = msg["params"].get("prompt", [])
    text = "\n".join(b.get("text", "") for b in blocks if b.get("type") == "text")
    if ARGS.trace:
        with LOCK:
            with open(ARGS.trace, "a", encoding="utf-8") as f:
                f.write(json.dumps({"role": ARGS.role, "cwd": cwd, "prompt": text[:240]}) + "\n")
    try:
        if ARGS.role == "orchestrator":
            handle_orchestrator(sid, text)
        elif ARGS.role == "reviewer":
            chunk(sid, "Revisão concluída: nenhum problema encontrado.")
        else:
            handle_worker(cwd, sid, text)
        send({"jsonrpc": "2.0", "id": rid, "result": {"stopReason": "end_turn"}})
    except Exception as exc:  # noqa: BLE001
        send({"jsonrpc": "2.0", "id": rid, "error": {"code": -32603, "message": str(exc)}})


def main():
    global ARGS
    ap = argparse.ArgumentParser()
    ap.add_argument("--role", default="worker", choices=["orchestrator", "worker", "reviewer"])
    ap.add_argument("--transport", default="acp", choices=["acp", "http", "stdio"])
    ap.add_argument("--file", default="")
    ap.add_argument("--content", default="")
    ap.add_argument("--break-first", action="store_true")
    ap.add_argument("--conflict", action="store_true")
    ap.add_argument("--trace", default="")
    ARGS = ap.parse_args()

    cwd = os.getcwd()
    mcp_caps = {
        "acp": ARGS.transport == "acp",
        "http": ARGS.transport == "http",
        "sse": False,
    }
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        msg = json.loads(line)
        if "id" in msg and "method" not in msg:
            cid = msg["id"]
            with LOCK:
                if cid in MCP_EVENTS:
                    PENDING_MCP[cid] = msg
                    MCP_EVENTS[cid].set()
            continue
        method = msg.get("method", "")
        if method == "initialize":
            send({"jsonrpc": "2.0", "id": msg["id"], "result": {
                "protocolVersion": 1,
                "agentCapabilities": {"loadSession": True, "mcpCapabilities": mcp_caps},
                "agentInfo": {"name": "fake-orch", "version": "1.0"}
            }})
        elif method in ("session/new", "session/load"):
            params = msg.get("params", {})
            cwd = params.get("cwd", cwd)
            MCP_SERVERS.clear()
            for s in params.get("mcpServers", []):
                MCP_SERVERS[s.get("name", "")] = s
            sid = params.get("sessionId") or str(uuid.uuid4())
            send({"jsonrpc": "2.0", "id": msg["id"], "result": {"sessionId": sid}})
        elif method == "session/prompt":
            threading.Thread(target=handle_prompt, args=(msg, cwd), daemon=True).start()
        elif method == "session/cancel":
            pass
        elif "id" in msg:
            send({"jsonrpc": "2.0", "id": msg["id"], "error": {"code": -32601, "message": "unsupported"}})


if __name__ == "__main__":
    main()
