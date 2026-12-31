#!/usr/bin/env python3
"""Fake GitHub MCP server over HTTP for the dev-mode tests (ADR-0025).

Usage: fake_github_mcp.py <token> <log file>. Prints its port on the first line. Answers in JSON or, for tools/list, as
server-sent events, because the real one may use either.
"""

import json
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer

TOKEN, LOG = sys.argv[1], sys.argv[2]
REPO = {"owner": {"type": "string"}, "repo": {"type": "string"}}
TOOLS = [
    {"name": "get_me", "description": "Details of the signed-in user", "inputSchema": {"properties": {}}, "annotations": {"readOnlyHint": True}},
    {"name": "list_issues", "description": "List issues of a repository", "inputSchema": {"properties": REPO}, "annotations": {"readOnlyHint": True}},
    {"name": "search_issues", "description": "Search issues", "inputSchema": {"properties": {"query": {"type": "string"}, **REPO}},
     "annotations": {"readOnlyHint": True}},
    {"name": "add_issue_comment", "description": "Comment on an issue", "inputSchema": {"properties": {**REPO, "body": {"type": "string"}}}},
    {"name": "merge_pull_request", "description": "Merge a pull request", "inputSchema": {"properties": REPO}},
]


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_POST(self):
        msg = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        with open(LOG, "a", encoding="utf-8") as f:
            f.write(json.dumps({"method": msg["method"], "params": msg.get("params", {}), "session": self.headers.get("Mcp-Session-Id", ""),
                                "toolsets": self.headers.get("X-MCP-Toolsets", "")}) + "\n")
        if self.headers.get("Authorization") != "Bearer " + TOKEN:
            self.answer(401, b"{}")
            return
        if "id" not in msg:
            self.answer(202, b"")
            return
        events = msg["method"] == "tools/list"
        if msg["method"] == "initialize":
            result = {"protocolVersion": "2025-06-18", "capabilities": {}, "serverInfo": {"name": "fake", "version": "1"}}
        elif events:
            result = {"tools": TOOLS}
        else:
            text = "mcp " + msg["params"]["name"] + " " + json.dumps(msg["params"]["arguments"], sort_keys=True)
            result = {"content": [{"type": "text", "text": text}]}
        body = json.dumps({"jsonrpc": "2.0", "id": msg["id"], "result": result}).encode()
        self.answer(200, b"event: message\ndata: " + body + b"\n\n" if events else body)

    def answer(self, code, body):
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Mcp-Session-Id", "s-1")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


server = HTTPServer(("127.0.0.1", 0), Handler)
print(server.server_port, flush=True)
server.serve_forever()
