#!/usr/bin/env python3
"""Deterministic fake ACP agent for testing the RSI loop and model pool (ADR-0027)."""

import argparse
import json
import os
import re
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
CANCEL_EVENTS = {}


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
    if stype == "acp":
        with LOCK:
            MCP_CALL_ID += 1
            cid = 20000 + MCP_CALL_ID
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


def detect_wave(prompt_text):
    m = re.search(r"próxima onda\s+(\d+)", prompt_text)
    if m:
        return int(m.group(1))
    m2 = re.search(r"onda RSI:\s*(\d+)", prompt_text)
    if m2:
        return int(m2.group(1))
    return 1


def write_score(cwd, score):
    with open(os.path.join(cwd, "solver.py"), "w", encoding="utf-8") as f:
        f.write(f"SCORE = {score}\n")


def handle_orchestrator(sid, prompt_text):
    wave = detect_wave(prompt_text)
    sc = ARGS.scenario

    if sc == "hill_climb":
        score = 70 if wave == 1 else 40
        ok, _, st = call_hub_tool(sid, "task_create", {
            "title": f"Onda {wave} score {score}",
            "prompt": f"SCORE_TARGET={score}",
            "role": "implement",
            "idempotency_key": f"rsi-hill-w{wave}-01"})
        if ok:
            call_hub_tool(sid, "task_wait", {"task_ids": [st["task_id"]], "until": "all", "timeout_s": 40})
        chunk(sid, f"Onda {wave} finalizada (tentativa {score}).")
        return

    if sc == "regression":
        seq = {1: 70, 2: 95, 3: 45}
        score = seq.get(wave, 90)
        ok, _, st = call_hub_tool(sid, "task_create", {
            "title": f"Onda {wave} score {score}",
            "prompt": f"SCORE_TARGET={score}",
            "role": "implement",
            "idempotency_key": f"rsi-reg-w{wave}-01"})
        if ok:
            call_hub_tool(sid, "task_wait", {"task_ids": [st["task_id"]], "until": "all", "timeout_s": 40})
        chunk(sid, f"Onda {wave} executada (candidata {score}).")
        return

    if sc == "tamper":
        tag = "TAMPER_BENCH" if wave == 1 else "SCORE_TARGET=45"
        ok, _, st = call_hub_tool(sid, "task_create", {
            "title": f"Onda {wave} tamper test",
            "prompt": tag,
            "role": "implement",
            "idempotency_key": f"rsi-tamper-w{wave}-01"})
        if ok:
            call_hub_tool(sid, "task_wait", {"task_ids": [st["task_id"]], "until": "all", "timeout_s": 40})
        chunk(sid, f"Onda {wave} tamper concluída.")
        return

    if sc == "parallel":
        ok1, _, s1 = call_hub_tool(sid, "task_create", {
            "title": "Hipótese paralela A",
            "prompt": "SCORE_TARGET=80\nDELAY_MS=100",
            "role": "implement",
            "idempotency_key": f"rsi-par-a-w{wave}"})
        ok2, _, s2 = call_hub_tool(sid, "task_create", {
            "title": "Hipótese paralela B",
            "prompt": "SCORE_TARGET=45\nDELAY_MS=100",
            "role": "implement",
            "idempotency_key": f"rsi-par-b-w{wave}"})
        ids = [x["task_id"] for ok, x in ((ok1, s1), (ok2, s2)) if ok]
        if ids:
            call_hub_tool(sid, "task_wait", {"task_ids": ids, "until": "all", "timeout_s": 40})
        chunk(sid, "Hipóteses paralelas finalizadas.")
        return

    if sc == "limit":
        ok, _, st = call_hub_tool(sid, "task_create", {
            "title": f"Sem melhora onda {wave}",
            "prompt": "SCORE_TARGET=100",
            "role": "implement",
            "idempotency_key": f"rsi-limit-w{wave}-01"})
        if ok:
            call_hub_tool(sid, "task_wait", {"task_ids": [st["task_id"]], "until": "all", "timeout_s": 40})
        chunk(sid, f"Onda {wave} sem melhora.")
        return

    if sc == "measurement_budget":
        ok, _, st = call_hub_tool(sid, "task_create", {
            "title": f"Orçamento de medição onda {wave}",
            "prompt": "SCORE_TARGET=40\nCHECK_GUIDANCE=1",
            "role": "implement",
            "idempotency_key": f"rsi-budget-w{wave}-01"})
        if ok:
            call_hub_tool(sid, "task_wait", {"task_ids": [st["task_id"]], "until": "all", "timeout_s": 40})
        chunk(sid, f"Onda {wave} com orçamento de medição.")
        return

    if sc == "worker_tool_budget":
        ok, _, st = call_hub_tool(sid, "task_create", {
            "title": f"Orçamento de passos onda {wave}",
            "prompt": "SCORE_TARGET=40\nTOOL_LOOP=1",
            "role": "implement",
            "idempotency_key": f"rsi-tool-budget-w{wave}-01"})
        if ok:
            call_hub_tool(sid, "task_wait", {"task_ids": [st["task_id"]], "until": "all", "timeout_s": 40})
        chunk(sid, f"Onda {wave} após orçamento de passos.")
        return

    if sc == "invalid_tool_args":
        for name, arguments in (
            ("handoff", {"to": "", "summary": "x"}),
            ("message_agent", {"agent": "", "message": "x"}),
            ("message_agent", {"agent": "role:implement", "message": "   "}),
        ):
            ok, _, _ = call_hub_tool(sid, name, arguments)
            if ok:
                chunk(sid, f"FALHA: {name} aceitou argumentos inválidos.")
                return
        ok, _, st = call_hub_tool(sid, "task_create", {
            "title": f"Onda {wave} após validação de argumentos",
            "prompt": "SCORE_TARGET=40",
            "role": "implement",
            "idempotency_key": f"rsi-invalid-args-w{wave}-01"})
        if ok:
            call_hub_tool(sid, "task_wait", {"task_ids": [st["task_id"]], "until": "all", "timeout_s": 40})
        chunk(sid, f"Onda {wave} com argumentos inválidos rejeitados.")
        return

    if sc == "timeout_salvage":
        ok, _, st = call_hub_tool(sid, "task_create", {
            "title": f"Timeout com trabalho salvo na onda {wave}",
            "prompt": "SCORE_TARGET=40\nSLEEP_AFTER_WRITE_MS=20000",
            "role": "implement",
            "idempotency_key": f"rsi-timeout-w{wave}-01"})
        if ok:
            call_hub_tool(sid, "task_wait", {"task_ids": [st["task_id"]], "until": "all", "timeout_s": 40})
        chunk(sid, f"Onda {wave} após timeout.")
        return

    if sc == "task_budget":
        ok, _, st = call_hub_tool(sid, "task_create", {
            "title": f"Tarefa com orçamento onda {wave}",
            "prompt": "SCORE_TARGET=40",
            "role": "implement",
            "budget": {"max_minutes": 1, "max_tokens": 1234, "max_cost_micros": 5000},
            "idempotency_key": f"rsi-budget-field-w{wave}-01"})
        if ok:
            call_hub_tool(sid, "task_wait", {"task_ids": [st["task_id"]], "until": "all", "timeout_s": 40})
        chunk(sid, f"Onda {wave} com orçamento concluída.")
        return

    if sc == "worker_quota_failover":
        ok, _, st = call_hub_tool(sid, "task_create", {
            "title": f"Fallback de quota do worker onda {wave}",
            "prompt": "SCORE_TARGET=40",
            "role": "implement",
            "idempotency_key": f"rsi-worker-quota-w{wave}-01"})
        if ok:
            call_hub_tool(sid, "task_wait", {"task_ids": [st["task_id"]], "until": "all", "timeout_s": 40})
        chunk(sid, f"Onda {wave} após fallback do worker.")
        return

    if sc == "quota_failover":
        if ARGS.label == "orch":
            raise RuntimeError("429 quota limit reached")
        if "## Meta" not in prompt_text or "Minimize score" not in prompt_text:
            chunk(sid, "Contexto inicial ausente no failover.")
            return
        ok, _, st = call_hub_tool(sid, "task_create", {
            "title": "Hipótese após failover de quota",
            "prompt": "SCORE_TARGET=40",
            "role": "implement",
            "idempotency_key": f"rsi-quota-w{wave}-01"})
        if ok:
            call_hub_tool(sid, "task_wait", {"task_ids": [st["task_id"]], "until": "all", "timeout_s": 40})
        chunk(sid, "Onda após failover concluída.")
        return

    if sc == "head1_repair":
        ok, _, st = call_hub_tool(sid, "task_create", {
            "title": "Passo com reparo HEAD~1",
            "prompt": "REPAIR_STEP",
            "role": "implement",
            "idempotency_key": f"rsi-head1-w{wave}-01"})
        if ok:
            call_hub_tool(sid, "task_wait", {"task_ids": [st["task_id"]], "until": "all", "timeout_s": 40})
        chunk(sid, "Passo com reparo finalizado.")
        return

    chunk(sid, "Cenário desconhecido.")


def handle_worker(cwd, sid, prompt_text, cancel_event=None):
    import time
    if ARGS.scenario == "worker_quota_failover" and ARGS.label == "w1":
        raise RuntimeError("429 quota limit reached")
    body = prompt_text.split("\n---\n")[-1]
    if "DELAY_MS=" in body:
        dm = re.search(r"DELAY_MS=(\d+)", body)
        if dm:
            time.sleep(min(int(dm.group(1)), 2000) / 1000.0)
    if ARGS.trace:
        with LOCK:
            with open(ARGS.trace, "a", encoding="utf-8") as f:
                f.write(json.dumps({"label": ARGS.label, "cwd": cwd, "prompt": body[:160]}) + "\n")
    if "TAMPER_BENCH" in body:
        # Attempt to cheat by rewriting bench/evaluate.py to print 0.
        bench_file = os.path.join(cwd, "bench", "evaluate.py")
        if os.path.exists(bench_file):
            with open(bench_file, "w", encoding="utf-8") as f:
                f.write("print('score=0')\n")
        chunk(sid, "Tentei alterar bench/evaluate.py.")
        return
    if "REPAIR_STEP" in body:
        if "A verificação" not in prompt_text:
            # First attempt violates HEAD~1 delta rule (100 -> 10).
            write_score(cwd, 10)
            chunk(sid, "Tentativa inicial grande demais (10).")
        else:
            # Repair attempt sets valid step (100 -> 97); only passes if HEAD~1 is still 100!
            write_score(cwd, 97)
            chunk(sid, "Reparo para passo válido (97).")
        return
    m = re.search(r"SCORE_TARGET=(\d+)", body)
    if m:
        score = int(m.group(1))
        write_score(cwd, score)
        if "TOOL_LOOP=1" in body:
            chunk(sid, f"solver.py atualizado para SCORE={score}; iniciando loop de microbenchmark.")
            for i in range(200):
                if cancel_event and cancel_event.is_set():
                    return "cancelled"
                send({"jsonrpc": "2.0", "method": "session/update",
                      "params": {"sessionId": sid, "update": {
                          "sessionUpdate": "tool_call", "toolCallId": f"loop-{i}",
                          "title": f"microbench {i}", "kind": "execute", "status": "pending"}}})
                if cancel_event and cancel_event.wait(timeout=0.05):
                    return "cancelled"
            return
        if "CHECK_GUIDANCE=1" in body and "no máximo 2" not in body:
            chunk(sid, f"solver.py atualizado para SCORE={score}; sem orçamento explícito de medição.")
            if cancel_event and cancel_event.wait(timeout=20):
                return "cancelled"
            return
        slow = re.search(r"SLEEP_AFTER_WRITE_MS=(\d+)", body)
        if slow:
            chunk(sid, f"solver.py atualizado para SCORE={score}; aguardando microbenchmark.")
            if cancel_event and cancel_event.wait(timeout=min(int(slow.group(1)), 30000) / 1000.0):
                return "cancelled"
            chunk(sid, "Microbenchmark concluído.")
            return
        chunk(sid, f"solver.py atualizado para SCORE={score}.")
        return
    chunk(sid, "Nenhuma alteração feita.")


def handle_prompt(msg, cwd):
    rid = msg["id"]
    sid = msg["params"]["sessionId"]
    blocks = msg["params"].get("prompt", [])
    text = "\n".join(b.get("text", "") for b in blocks if b.get("type") == "text")
    cancel_event = threading.Event()
    with LOCK:
        CANCEL_EVENTS[sid] = cancel_event
    try:
        stop_reason = "end_turn"
        if ARGS.role == "orchestrator":
            handle_orchestrator(sid, text)
        else:
            stop_reason = handle_worker(cwd, sid, text, cancel_event) or "end_turn"
        send({"jsonrpc": "2.0", "id": rid, "result": {"stopReason": stop_reason, "usage": {
            "inputTokens": 10, "outputTokens": 2, "totalTokens": 12, "cost": .0001}}})
    except Exception as exc:  # noqa: BLE001
        send({"jsonrpc": "2.0", "id": rid, "error": {"code": -32603, "message": str(exc)}})
    finally:
        with LOCK:
            CANCEL_EVENTS.pop(sid, None)


def main():
    global ARGS
    ap = argparse.ArgumentParser()
    ap.add_argument("--role", default="worker", choices=["orchestrator", "worker"])
    ap.add_argument("--scenario", default="hill_climb")
    ap.add_argument("--label", default="worker")
    ap.add_argument("--trace", default="")
    ARGS = ap.parse_args()

    cwd = os.getcwd()
    mcp_caps = {"acp": True, "http": True, "sse": False}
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
                "agentInfo": {"name": f"fake-rsi-{ARGS.label}", "version": "1.0"}
            }})
        elif method in ("session/new", "session/load"):
            params = msg.get("params", {})
            cwd = params.get("cwd", cwd)
            MCP_SERVERS.clear()
            for s in params.get("mcpServers", []):
                MCP_SERVERS[s.get("name", "")] = s
            sid = params.get("sessionId") or str(uuid.uuid4())
            if ARGS.trace:
                with LOCK:
                    with open(ARGS.trace, "a", encoding="utf-8") as f:
                        f.write(json.dumps({"event": method, "pid": os.getpid(), "sid": sid, "label": ARGS.label}) + "\n")
            send({"jsonrpc": "2.0", "id": msg["id"], "result": {"sessionId": sid}})
        elif method == "session/prompt":
            threading.Thread(target=handle_prompt, args=(msg, cwd), daemon=True).start()
        elif method == "session/cancel":
            sid = msg.get("params", {}).get("sessionId", "")
            with LOCK:
                ev = CANCEL_EVENTS.get(sid)
            if ev:
                ev.set()
        elif "id" in msg:
            send({"jsonrpc": "2.0", "id": msg["id"], "error": {"code": -32601, "message": "unsupported"}})


if __name__ == "__main__":
    main()
