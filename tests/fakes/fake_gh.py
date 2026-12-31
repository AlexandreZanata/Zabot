#!/usr/bin/env -S python3 -I
"""Fake `gh` for the dev-mode tests (ADR-0025). Never touches the network.

Next to the program: `gh.log` gets one JSON line per call (arguments, GH_REPO, whether a token came in the environment,
folder), `token` holds the secret that `gh auth token` prints. FAKE_GH_DIR is not used: agents cannot set it.
"""

import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(sys.argv[0]))
ARGS = sys.argv[1:]


def read(name):
    with open(os.path.join(HERE, name), encoding="utf-8") as f:
        return f.read().strip()


def main():
    stdin = "" if sys.stdin.isatty() else sys.stdin.read()
    with open(os.path.join(HERE, "gh.log"), "a", encoding="utf-8") as f:
        f.write(json.dumps({"args": ARGS, "repo": os.environ.get("GH_REPO", ""), "token": os.environ.get("GH_TOKEN", "") == read("token"),
                            "cwd": os.getcwd(), "stdin": stdin}) + "\n")
    line = " ".join(ARGS)
    if line.startswith("auth status"):
        print("github.com\n  ✓ Logged in to github.com account dona (keyring)\n  - Active account: true")
        print("  ✓ Logged in to github.com account trabalho (keyring)\n  - Active account: false")
    elif line.startswith("auth token"):
        print(read("token"))
    elif os.environ.get("GH_TOKEN", "") != read("token"):
        sys.exit("HTTP 401: Bad credentials")
    elif line.startswith("api --paginate user/repos"):
        print('{"full_name":"acme/shop","private":true,"description":"Loja","pushed_at":"2026-12-20T00:00:00Z"}')
        print('{"full_name":"acme/site","private":false,"description":null,"pushed_at":"2026-12-19T00:00:00Z"}')
    elif line.startswith("pr list") and "--head" in ARGS:
        print("[]")
    elif line.startswith("repo view"):
        print("main")
    elif line.startswith("pr create"):
        print("https://github.com/acme/shop/pull/7")
    elif line.startswith("issue list"):
        print(f"12  Botão quebrado  (segredo: {os.environ['GH_TOKEN']})")
    else:
        print("feito: " + line)


if __name__ == "__main__":
    main()
