#!/usr/bin/env python3
"""Fake app for the connector tests: an MCP server over stdio, like the ones the connectors start.

Every tools/call is appended to --trace as one JSON object, so a test can count what really reached the app.
The tool `slow_post` records the call and never answers (the app did it, the client saw a timeout).
"""

import argparse
import json
import os
import sys

TOOLS = ["search_posts", "create_draft", "post_now", "delete_post", "slow_post"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--trace", required=True)
    args = ap.parse_args()
    for line in sys.stdin:
        msg = json.loads(line)
        method, rid = msg.get("method"), msg.get("id")
        if method == "initialize":
            result = {"protocolVersion": "2025-06-18", "capabilities": {"tools": {}},
                      "serverInfo": {"name": "fake-app", "version": "1"}}
        elif method == "tools/list":
            result = {"tools": [{"name": t, "description": f"Ferramenta {t}",
                                 "inputSchema": {"type": "object", "properties": {"text": {"type": "string"}}}}
                                for t in TOOLS]}
        elif method == "tools/call":
            params = msg.get("params", {})
            with open(args.trace, "a", encoding="utf-8") as f:
                f.write(json.dumps({"tool": params.get("name"), "arguments": params.get("arguments"),
                                    "has_secret": bool(os.environ.get("APP_TOKEN"))}) + "\n")
            if params.get("name") == "slow_post":
                continue
            result = {"content": [{"type": "text", "text": f"feito: {params.get('name')}"}]}
        else:
            continue
        sys.stdout.write(json.dumps({"jsonrpc": "2.0", "id": rid, "result": result}) + "\n")
        sys.stdout.flush()


if __name__ == "__main__":
    main()
