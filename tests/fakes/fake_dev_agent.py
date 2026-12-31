#!/usr/bin/env -S python3 -I
"""Fake ACP agent for the dev-mode tests (INV-01: no real model is called).

It does what the last line of the prompt that starts with `!do ` says: a JSON list of steps.

  ["write", path, text]      writes a file (relative to its folder)
  ["append", path, text]
  ["remove", path]
  ["sh", command]            runs a command; its output and exit code go to the answer
  ["tool", name, arguments]  calls a hub tool; its text goes to the answer. "$task" in the arguments is the last task id
  ["say", text]
  ["prompt"]                 answers with the whole prompt that it received
  ["sleep", seconds]
  ["hang"]                   never finishes; only session/cancel ends the turn

Without `!do` it answers "ok". When it is asked for the memory page, it writes one. FAKE_AGENT_NAME in the environment, or
the name of the program, is what it calls itself.
"""

import json
import os
import subprocess
import sys
import threading
import time
import uuid

LOCK = threading.Lock()
NAME = os.environ.get("FAKE_AGENT_NAME") or os.path.basename(sys.argv[0])


def send(obj):
    with LOCK:
        sys.stdout.write(json.dumps(obj) + "\n")
        sys.stdout.flush()


def update(sid, body):
    send({"jsonrpc": "2.0", "method": "session/update", "params": {"sessionId": sid, "update": body}})


def say(sid, text):
    update(sid, {"sessionUpdate": "agent_message_chunk", "content": {"type": "text", "text": text}})


def hub(server, name, arguments):
    """One call through the stdio bridge, like an agent without HTTP or MCP over ACP."""
    if not server:
        return False, "sem hub", {}
    env = dict(os.environ)
    for kv in server.get("env", []):
        env[kv["name"]] = kv["value"]
    p = subprocess.Popen([server["command"], *server.get("args", [])], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.PIPE, text=True, env=env)
    p.stdin.write(json.dumps({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                              "params": {"name": name, "arguments": arguments}}) + "\n")
    p.stdin.flush()
    line = p.stdout.readline()
    p.stdin.close()
    p.wait(timeout=10)
    data = json.loads(line) if line else {}
    result = data.get("result")
    if result is None:
        return False, json.dumps(data.get("error", "sem resposta"), ensure_ascii=False), {}
    text = "".join(c.get("text", "") for c in result.get("content", []))
    return not result.get("isError", False), text, result.get("structuredContent", {})


class Turn(threading.Thread):
    def __init__(self, mid, sid, session, text):
        super().__init__(daemon=True)
        self.mid, self.sid, self.session, self.text = mid, sid, session, text
        self.cancelled = threading.Event()

    def run(self):
        try:
            self.steps()
        except Exception as e:  # noqa: BLE001 — the test reads it in the answer
            say(self.sid, f"ERRO {type(e).__name__}: {e}")
        send({"jsonrpc": "2.0", "id": self.mid,
              "result": {"stopReason": "cancelled" if self.cancelled.is_set() else "end_turn",
                         "usage": {"inputTokens": 100, "outputTokens": 20, "totalTokens": 120}}})

    def steps(self):
        orders = [line for line in self.text.split("\n") if line.startswith("!do ")]
        if "registro desta tarefa para a memória" in self.text:
            say(self.sid, "# Registro do agente\n\n## Pedido\nO que o dono pediu.\n\n## O que mudou\nArquivos do projeto, "
                          "conforme o commit.\n")
            return
        if not orders:
            say(self.sid, "ok")
            return
        task = ""
        for n, step in enumerate(json.loads(orders[-1][4:])):
            if self.cancelled.is_set():
                return
            kind, args = step[0], step[1:]
            path = os.path.join(self.session["cwd"], args[0]) if kind in ("write", "append", "remove") else ""
            if kind in ("write", "append"):
                call = {"toolCallId": f"t{n}", "title": f"Editar {args[0]}", "kind": "edit"}
                update(self.sid, {"sessionUpdate": "tool_call", "status": "in_progress", **call})
                try:
                    os.makedirs(os.path.dirname(path), exist_ok=True)
                    with open(path, "w" if kind == "write" else "a", encoding="utf-8") as f:
                        f.write(args[1])
                    status = "completed"
                except OSError as e:
                    say(self.sid, f"[não escrevi {args[0]}: {e.strerror}]")
                    status = "failed"
                update(self.sid, {"sessionUpdate": "tool_call_update", "toolCallId": call["toolCallId"], "status": status})
            elif kind == "remove":
                os.remove(path)
            elif kind == "sh":
                r = subprocess.run(args[0], shell=True, cwd=self.session["cwd"], capture_output=True, text=True, timeout=60)
                say(self.sid, f"[sh {r.returncode}] {r.stdout}{r.stderr}")
            elif kind == "tool":
                arguments = json.loads(json.dumps(args[1] if len(args) > 1 else {}).replace("$task", task))
                ok, text, extra = hub(self.session["hub"], args[0], arguments)
                task = extra.get("task_id", task)
                say(self.sid, f"[{args[0]} {'ok' if ok else 'falhou'}] {text}\n")
            elif kind == "say":
                say(self.sid, args[0])
            elif kind == "config":
                say(self.sid, json.dumps(self.session["config"], sort_keys=True))
            elif kind == "prompt":
                say(self.sid, self.text.replace("!do", "! do"))
            elif kind == "sleep":
                self.cancelled.wait(args[0])
            elif kind == "hang":
                self.cancelled.wait()


def options(config):
    """What the session offers now. The efforts and ultracode depend on the model, as in Claude Code."""
    def select(key, category, *values):
        return {"id": key, "name": key, "category": category, "type": "select", "currentValue": config[key],
                "options": [{"value": v, "name": v.title(), "description": "Fake 9" if v == "default" else ""} for v in values]}
    out = [select("model", "model", "default", "fake-1", "fake-2", "fake-forbidden")]
    if config["model"] != "fake-1":
        out += [select("effort", "thought_level", "default", "low", *(["max"] if config["model"] == "fake-2" else [])),
                select("ultracode", "model_config", "on", "off")]
    return out


def main():
    sessions, turns = {}, {}
    for line in sys.stdin:
        if not line.strip():
            continue
        msg = json.loads(line)
        method, mid, params = msg.get("method"), msg.get("id"), msg.get("params") or {}
        sid = params.get("sessionId", "")
        if method == "initialize":
            send({"jsonrpc": "2.0", "id": mid, "result": {"protocolVersion": 1, "agentCapabilities": {"loadSession": False},
                                                          "agentInfo": {"name": NAME, "version": "1"}}})
        elif method == "session/new":
            sid = str(uuid.uuid4())
            servers = [m for m in params.get("mcpServers", []) if m.get("command")]
            sessions[sid] = {"cwd": params.get("cwd") or os.getcwd(), "hub": servers[0] if servers else None}
            sessions[sid]["config"] = {"model": "default", "effort": "default", "ultracode": "off"}
            if NAME == "gemini":  # lists its models apart, like Gemini CLI
                send({"jsonrpc": "2.0", "id": mid, "result": {"sessionId": sid, "models": {"currentModelId": "auto", "availableModels": [
                    {"modelId": "auto", "name": "Auto"}, {"modelId": "fake-pro", "name": "Fake Pro"}]}}})
            else:
                send({"jsonrpc": "2.0", "id": mid, "result": {"sessionId": sid, "configOptions": options(sessions[sid]["config"])}})
        elif method == "session/set_config_option":
            config = sessions[sid]["config"]
            offered = {o["id"]: [v["value"] for v in o["options"]] for o in options(config)}
            if NAME == "gemini" or params["value"] == "fake-forbidden" or params["value"] not in offered.get(params["configId"], []):
                send({"jsonrpc": "2.0", "id": mid, "error": {"code": -32602, "message": f"refused: {params['configId']}={params['value']}"}})
                continue
            config[params["configId"]] = params["value"]
            if params["configId"] == "model" and params["value"] == "fake-1":
                config.update(effort="default", ultracode="off")
            send({"jsonrpc": "2.0", "id": mid, "result": {"configOptions": options(config)}})
        elif method == "session/set_model":
            sessions[sid]["config"]["model"] = params["modelId"]
            send({"jsonrpc": "2.0", "id": mid, "result": {}})
        elif method == "session/set_mode":
            send({"jsonrpc": "2.0", "id": mid, "result": {}})
        elif method == "session/cancel":
            if sid in turns:
                turns[sid].cancelled.set()
        elif method == "session/prompt":
            text = "".join(b.get("text", "") for b in params.get("prompt", []) if b.get("type") == "text")
            turns[sid] = Turn(mid, sid, sessions[sid], text)
            turns[sid].start()
        elif method and mid is not None:
            send({"jsonrpc": "2.0", "id": mid, "error": {"code": -32601, "message": f"unsupported: {method}"}})
    time.sleep(0)


if __name__ == "__main__":
    main()
