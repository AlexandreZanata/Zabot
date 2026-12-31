#!/usr/bin/env -S python3 -I
"""Fake ai-memory server over stdio, for the tests of the memory client (ADR-0024).

Keeps one JSON file in --data-dir. A file `mode` next to this program changes how it behaves:
  down    exits at once
  lossy   accepts a page and stores another text (the read back has to notice)
  silent  never answers
"""

import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(sys.argv[0]))


def mode():
    try:
        with open(os.path.join(HERE, "mode"), encoding="utf-8") as f:
            return f.read().strip()
    except OSError:
        return ""


def main():
    data = os.path.join(sys.argv[sys.argv.index("--data-dir") + 1], "pages.json")
    if mode() == "down":
        sys.exit("o disco da memória falhou")
    try:
        with open(data, encoding="utf-8") as f:
            pages = json.load(f)
    except (OSError, ValueError):
        pages = {}

    def call(name, a):
        project = pages.setdefault(a["project"], {})
        if name == "memory_write_page":
            body = "outro texto" if mode() == "lossy" else a["body"]
            project[a["path"]] = {"path": a["path"], "title": body.strip().split("\n")[0].lstrip("# "), "body": body}
            with open(data, "w", encoding="utf-8") as f:
                json.dump(pages, f)
            return {"path": a["path"]}
        if name == "memory_read_page":
            if a["path"] not in project:
                raise KeyError("page not found")
            return project[a["path"]]
        if name == "memory_query":
            words = [w.strip('"*').lower() for w in re.split(r"\s+OR\s+|\s+", a["query"]) if w]
            hits = [{"path": p["path"], "title": p["title"], "snippet": p["body"][:300]} for p in project.values()
                    if any(w in p["body"].lower() for w in words)]
            return {"hits": hits[: a.get("limit", 10)]}
        if name == "memory_recent":
            return [{"path": p["path"], "title": p["title"]} for p in reversed(list(project.values()))][: a.get("limit", 10)]
        if name == "memory_delete_page":
            project.pop(a["path"], None)
            return {}
        raise KeyError(name)

    for line in sys.stdin:
        msg = json.loads(line)
        if msg.get("id") is None or mode() == "silent":
            continue
        if msg["method"] == "initialize":
            result = {"protocolVersion": "2025-06-18", "capabilities": {"tools": {}}, "serverInfo": {"name": "fake", "version": "1"}}
        else:
            try:
                result = {"content": [{"type": "text", "text": json.dumps(call(msg["params"]["name"], msg["params"]["arguments"]))}]}
            except KeyError as e:
                result = {"isError": True, "content": [{"type": "text", "text": str(e.args[0])}]}
        print(json.dumps({"jsonrpc": "2.0", "id": msg["id"], "result": result}), flush=True)


if __name__ == "__main__":
    main()
