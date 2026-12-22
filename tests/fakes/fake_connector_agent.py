#!/usr/bin/env python3
"""Fake ACP agent for the connector tests (INV-01: no real model is called).

It obeys the lines of the prompt that start with a command, calling the hub it received in session/new:

  FIND <query>            find_tools
  CALL <tool> <json>      call_tool, waits for the answer
  TWICE <tool> <json>     two identical call_tool at the same time
  READ <path>             asks zabot for a file (fs/read_text_file)
  WRITE <path>            asks zabot to write a file (fs/write_text_file)

Environment: FAKE_AGENT_TRACE (file; one JSON object per event) and FAKE_AGENT_MCP (http, stdio or acp: what the agent
says it supports).
"""

import json
import os
import subprocess
import sys
import threading
import urllib.request

LOCK = threading.Lock()
TRACE = os.environ["FAKE_AGENT_TRACE"]
MODE = os.environ.get("FAKE_AGENT_MCP", "stdio")
SERVERS = {}
WAITING = {}
NEXT_ID = [1000]
CANCELLED = threading.Event()


def send(obj):
    with LOCK:
        sys.stdout.write(json.dumps(obj) + "\n")
        sys.stdout.flush()


def trace(**event):
    with LOCK, open(TRACE, "a", encoding="utf-8") as f:
        f.write(json.dumps(event) + "\n")


def unpack(result):
    return "".join(c.get("text", "") for c in result.get("content", [])), not result.get("isError", False)


def call_hub(name, arguments):
    server = SERVERS.get("hub")
    if not server:
        return "no hub", False
    rpc = {"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": {"name": name, "arguments": arguments}}
    if server["type"] == "http":
        headers = {"Content-Type": "application/json", **{h["name"]: h["value"] for h in server["headers"]}}
        req = urllib.request.Request(server["url"], json.dumps(rpc).encode(), headers, method="POST")
        with urllib.request.urlopen(req, timeout=60) as resp:
            return unpack(json.loads(resp.read())["result"])
    if server["type"] == "stdio":
        env = {**os.environ, **{e["name"]: e["value"] for e in server["env"]}}
        proc = subprocess.Popen([server["command"], *server["args"]], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                text=True, env=env)
        try:
            proc.stdin.write(json.dumps(rpc) + "\n")
            proc.stdin.flush()
            return unpack(json.loads(proc.stdout.readline())["result"])
        finally:
            proc.kill()
            proc.wait()
    msg = ask_client("mcp/message", {"serverId": server["serverId"], "method": "tools/call", "params": rpc["params"]})
    return unpack(msg["result"]["result"])


def ask_client(method, params):
    with LOCK:
        NEXT_ID[0] += 1
        rid = NEXT_ID[0]
        slot = WAITING[rid] = {"event": threading.Event()}
    send({"jsonrpc": "2.0", "id": rid, "method": method, "params": params})
    slot["event"].wait(60)
    return slot["message"]


def run_file(word, session, path):
    params = {"sessionId": session, "path": path}
    if word == "WRITE":
        params["content"] = "{}"
    msg = ask_client("fs/write_text_file" if word == "WRITE" else "fs/read_text_file", params)
    trace(event="file_result", path=path, ok="error" not in msg, text=json.dumps(msg.get("result") or msg.get("error")))


def run_call(name, arguments):
    try:
        text, ok = call_hub(name, arguments)
    except Exception as e:  # noqa: BLE001 — the test reads the outcome from the trace
        text, ok = f"{type(e).__name__}: {e}", False
    trace(event="tool_result", tool=arguments.get("name", name), ok=ok, text=text)


def run_prompt(rid, session, text):
    trace(event="prompt", text=text)
    threads = []
    for line in text.splitlines():
        word, _, rest = line.partition(" ")
        if word == "FIND":
            threads.append(threading.Thread(target=run_call, args=("find_tools", {"query": rest}), daemon=True))
        elif word in ("READ", "WRITE"):
            threads.append(threading.Thread(target=run_file, args=(word, session, rest), daemon=True))
        elif word in ("CALL", "TWICE"):
            tool, _, raw = rest.partition(" ")
            for _ in range(2 if word == "TWICE" else 1):
                threads.append(threading.Thread(
                    target=run_call, args=("call_tool", {"name": tool, "arguments": json.loads(raw or "{}")}), daemon=True))
        else:
            continue
        if word != "TWICE":
            threads[-1].start()
            while threads[-1].is_alive() and not CANCELLED.is_set():
                threads[-1].join(0.02)
        else:
            for t in threads[-2:]:
                t.start()
            while any(t.is_alive() for t in threads[-2:]) and not CANCELLED.is_set():
                threads[-1].join(0.02)
        if CANCELLED.is_set():
            break
    send({"jsonrpc": "2.0", "method": "session/update",
          "params": {"sessionId": session, "update": {"sessionUpdate": "agent_message_chunk",
                                                      "content": {"type": "text", "text": "ok"}}}})
    reason = "cancelled" if CANCELLED.is_set() else "end_turn"
    trace(event="turn_end", reason=reason)
    send({"jsonrpc": "2.0", "id": rid, "result": {"stopReason": reason}})


def main():
    for line in sys.stdin:
        msg = json.loads(line)
        method, rid, params = msg.get("method"), msg.get("id"), msg.get("params", {})
        if method is None:
            slot = WAITING.pop(rid, None)
            if slot:
                slot["message"] = msg
                slot["event"].set()
        elif method == "initialize":
            send({"jsonrpc": "2.0", "id": rid, "result": {"protocolVersion": 1, "agentCapabilities": {
                "mcpCapabilities": {MODE: True} if MODE != "stdio" else {}}}})
        elif method == "session/new":
            trace(event="session_new", params=params)
            SERVERS.update({s["name"]: s for s in params.get("mcpServers", [])})
            send({"jsonrpc": "2.0", "id": rid, "result": {"sessionId": "s1"}})
        elif method == "session/prompt":
            CANCELLED.clear()
            text = "\n".join(b.get("text", "") for b in params["prompt"] if b.get("type") == "text")
            threading.Thread(target=run_prompt, args=(rid, params["sessionId"], text), daemon=True).start()
        elif method == "session/cancel":
            CANCELLED.set()
        elif rid is not None:
            send({"jsonrpc": "2.0", "id": rid, "result": {}})


if __name__ == "__main__":
    main()
