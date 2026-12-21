#!/usr/bin/env python3
"""End-to-end tests for benchmark catalog sync, auto recommend/plan, and economic cascade escalation."""

import argparse
import http.server
import json
import os
import subprocess
import sys
import tempfile
import threading


class MockAAHandler(http.server.BaseHTTPRequestHandler):
    expected_key = "test-aa-secret"

    def do_GET(self):
        if self.headers.get("x-api-key") != self.expected_key:
            self.send_response(401)
            self.end_headers()
            return
        payload = {
            "data": [
                {
                    "slug": "deepseek-v4.1-flash-free",
                    "name": "DeepSeek V4.1 Flash",
                    "model_creator": {"slug": "deepseek", "name": "DeepSeek"},
                    "evaluations": {
                        "artificial_analysis_intelligence_index": 39.0,
                        "artificial_analysis_coding_index": 56.0,
                    },
                    "pricing": {"price_1m_input_tokens": 0.14, "price_1m_output_tokens": 0.28},
                    "median_output_tokens_per_second": 145.0,
                    "median_time_to_first_token_seconds": 0.45,
                }
            ]
        }
        body = json.dumps(payload).encode("utf-8")
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, fmt, *args):
        return


def validate_catalog_schema(catalog_path: str) -> None:
    try:
        import jsonschema
    except ImportError:
        return
    repo = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    schema_path = os.path.join(repo, "docs", "protocol", "schemas", "model-catalog.schema.json")
    with open(schema_path, encoding="utf-8") as sf:
        schema = json.load(sf)
    with open(catalog_path, encoding="utf-8") as cf:
        data = json.load(cf)
    jsonschema.validate(instance=data, schema=schema)
    print("[ok] catalog validates against model-catalog.schema.json")


def test_catalog_sync_and_auto_cli(zabotctl: str) -> None:
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), MockAAHandler)
    port = server.server_address[1]
    t = threading.Thread(target=server.serve_forever, daemon=True)
    t.start()
    try:
        with tempfile.TemporaryDirectory() as tmp:
            env = os.environ.copy()
            env["ZABOT_DATA_DIR"] = os.path.join(tmp, "data")
            env["ARTIFICIAL_ANALYSIS_API_KEY"] = MockAAHandler.expected_key

            ext_path = os.path.join(tmp, "ext.json")
            with open(ext_path, "w", encoding="utf-8") as f:
                json.dump({"models": {"claude-sonnet": {"terminal_bench": 86.0}}}, f)

            out_cat = os.path.join(tmp, "synced-catalog.json")
            sync_run = subprocess.run(
                [zabotctl, "--lang", "en", "catalog", "sync",
                 "--aa-url", f"http://127.0.0.1:{port}/models",
                 "--merge-json", ext_path,
                 "--out", out_cat],
                env=env, capture_output=True, text=True, check=True,
            )
            assert "Artificial Analysis" in sync_run.stdout, sync_run.stdout
            validate_catalog_schema(out_cat)

            with open(out_cat, encoding="utf-8") as f:
                synced = json.load(f)
            by_id = {m["id"]: m for m in synced["models"]}
            assert abs(by_id["deepseek-v4.1-flash-free"]["benchmarks"]["aa_intelligence"] - 0.39) < 1e-6
            assert by_id["deepseek-v4.1-flash-free"]["billing"]["mode"] == "free"
            assert abs(by_id["claude-sonnet-5.5"]["benchmarks"]["terminal_bench"] - 0.86) < 1e-6
            print("[ok] catalog sync merged AA v2 mock + external snapshot")

            # Build orchestrator config with free, go, sonnet, opus.
            proj = os.path.join(tmp, "proj")
            os.makedirs(proj, exist_ok=True)
            cfg_path = os.path.join(tmp, "orch.json")
            with open(cfg_path, "w", encoding="utf-8") as f:
                json.dump({
                    "name": "auto-cli-test",
                    "project": proj,
                    "agents": {
                        "oc-free": {"agent": "opencode", "model": "opencode/deepseek-v4.1-flash-free", "command": "true"},
                        "oc-go": {"agent": "opencode-go", "model": "opencode-go/deepseek-v4.1-flash", "command": "true"},
                        "cl-sonnet": {"agent": "claude-code", "model": "sonnet", "command": "true"},
                        "cl-opus": {"agent": "claude-code", "model": "opus", "command": "true"},
                    },
                    "roles": {
                        "orchestrator": {"agents": ["oc-go", "cl-sonnet", "oc-free"]},
                        "implement": {"agents": ["oc-free", "oc-go", "cl-sonnet", "cl-opus"]},
                        "review": {"agents": ["oc-free", "oc-go", "cl-sonnet", "cl-opus"]},
                    },
                    "auto": {"enabled": True, "profile": "free_first", "catalog_path": out_cat},
                }, f)

            rec_free = subprocess.run(
                [zabotctl, "--lang", "pt", "auto", "recommend", "--config", cfg_path,
                 "--role", "implement", "--profile", "free_first", "--json"],
                env=env, capture_output=True, text=True, check=True,
            )
            df = json.loads(rec_free.stdout)
            assert df["selected_profile"] == "oc-free", df
            assert df["estimated_savings_pct"] > 90.0, df
            assert "Selecionado" in df["reason"], df

            rec_perf = subprocess.run(
                [zabotctl, "--lang", "en", "auto", "recommend", "--config", cfg_path,
                 "--role", "research", "--profile", "performance", "--allow", "oc-free,oc-go,cl-sonnet", "--json"],
                env=env, capture_output=True, text=True, check=True,
            )
            dp = json.loads(rec_perf.stdout)
            assert dp["selected_profile"] == "cl-sonnet", dp  # opus excluded by allowlist!
            assert dp["selected_effort"] in ("high", "xhigh", "max"), dp
            assert "Selected" in dp["reason"], dp

            plan = subprocess.run(
                [zabotctl, "--lang", "en", "auto", "plan", "--config", cfg_path, "--profile", "budget_guard", "--json"],
                env=env, capture_output=True, text=True, check=True,
            )
            pl = json.loads(plan.stdout)
            assert pl["roles"]["review"]["selected_agent"] != pl["roles"]["implement"]["selected_agent"] or \
                   pl["roles"]["review"]["found"] is True
            print("[ok] auto recommend/plan verified in PT and EN with allowlist & diversity")
    finally:
        server.shutdown()


def test_economic_cascade_end_to_end(zabotctl: str) -> None:
    repo = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    fake_agent = os.path.join(repo, "tests", "fakes", "fake_orchestrator_agent.py")
    if not os.path.exists(fake_agent):
        print("[skip] fake_orchestrator_agent.py not found")
        return

    with tempfile.TemporaryDirectory() as tmp:
        data_dir = os.path.join(tmp, "data")
        proj = os.path.join(tmp, "proj")
        os.makedirs(proj, exist_ok=True)
        subprocess.run(["git", "init", "-b", "main"], cwd=proj, check=True, capture_output=True)
        subprocess.run(["git", "config", "user.email", "test@example.com"], cwd=proj, check=True)
        subprocess.run(["git", "config", "user.name", "Test"], cwd=proj, check=True)
        with open(os.path.join(proj, "README.md"), "w", encoding="utf-8") as f:
            f.write("cascade test\n")
        subprocess.run(["git", "add", "."], cwd=proj, check=True)
        subprocess.run(["git", "commit", "-m", "init"], cwd=proj, check=True, capture_output=True)

        # Tiny fake agent wrapper that writes a broken alpha.txt when model=free, and fixed when model=sonnet!
        wrapper = os.path.join(tmp, "cascade_agent.py")
        with open(wrapper, "w", encoding="utf-8") as f:
            f.write("""#!/usr/bin/env python3
import json, os, sys
mode = sys.argv[1]
def send(o):
    sys.stdout.write(json.dumps(o) + "\\n"); sys.stdout.flush()
sid = "s1"
created = False
while True:
    line = sys.stdin.readline()
    if not line:
        break
    m = json.loads(line)
    mid = m.get("id")
    meth = m.get("method")
    if meth == "initialize":
        send({"jsonrpc":"2.0","id":mid,"result":{"protocolVersion":1,"agentCapabilities":{"mcpCapabilities":{"http":True,"sse":False,"acp":True}}}})
    elif meth == "session/new":
        send({"jsonrpc":"2.0","id":mid,"result":{"sessionId":sid}})
    elif meth == "session/prompt":
        if mode == "orch" and not created:
            created = True
            send({"jsonrpc":"2.0","id":99,"method":"mcp/message","params":{"method":"tools/call","params":{"name":"task_create","arguments":{"idempotency_key":"cascade-task-01","title":"Write alpha","prompt":"Create alpha.txt with ok","role":"implement","workspace":"new","verify":True}}}})
            r = json.loads(sys.stdin.readline())
            res = r.get("result", {}).get("result", {})
            sc = res.get("structuredContent", {})
            tid = sc.get("task_id") or sc.get("id")
            if not tid:
                sys.stderr.write(f"unexpected task_create response: {r!r}\\n")
                sys.exit(2)
            send({"jsonrpc":"2.0","id":100,"method":"mcp/message","params":{"method":"tools/call","params":{"name":"task_wait","arguments":{"task_ids":[tid],"timeout_s":30}}}})
            sys.stdin.readline()
            send({"jsonrpc":"2.0","method":"session/update","params":{"sessionId":sid,"update":{"sessionUpdate":"agent_message_chunk","content":{"type":"text","text":"done"}}}})
            send({"jsonrpc":"2.0","id":mid,"result":{"stopReason":"end_turn"}})
        elif mode == "orch":
            send({"jsonrpc":"2.0","method":"session/update","params":{"sessionId":sid,"update":{"sessionUpdate":"agent_message_chunk","content":{"type":"text","text":"done"}}}})
            send({"jsonrpc":"2.0","id":mid,"result":{"stopReason":"end_turn"}})
        elif mode == "free":
            with open("alpha.txt", "w") as out: out.write("broken\\n")
            send({"jsonrpc":"2.0","id":mid,"result":{"stopReason":"end_turn"}})
        else:
            with open("alpha.txt", "w") as out: out.write("ok\\n")
            send({"jsonrpc":"2.0","id":mid,"result":{"stopReason":"end_turn"}})
""")
        os.chmod(wrapper, 0o755)

        cfg_path = os.path.join(tmp, "orch.json")
        with open(cfg_path, "w", encoding="utf-8") as f:
            json.dump({
                "name": "cascade-e2e",
                "project": proj,
                "goal": "Create alpha.txt with ok",
                "agents": {
                    "orch": {"agent": "opencode-go", "model": "opencode-go/deepseek-v4.1-flash", "effort": "high", "command": sys.executable, "args": [wrapper, "orch"]},
                    "w-free": {"agent": "opencode", "model": "opencode/deepseek-v4.1-flash-free", "effort": "max", "command": sys.executable, "args": [wrapper, "free"]},
                    "w-sonnet": {"agent": "claude-code", "model": "sonnet", "effort": "max", "command": sys.executable, "args": [wrapper, "sonnet"]},
                },
                "roles": {
                    "orchestrator": {"agents": ["orch"], "assign": "failover"},
                    "implement": {"agents": ["w-free", "w-sonnet"]},
                },
                "auto": {
                    "enabled": True,
                    "profile": "free_first",
                    "allow_models": ["w-free", "w-sonnet"],
                    "cascade": True,
                    "cascade_max_steps": 1,
                },
                "verify": {"command": "grep -qx ok alpha.txt", "retries": 2},
                "limits": {"max_orchestrator_turns": 4},
                "sandbox": {"mode": "none"},
            }, f)

        env = os.environ.copy()
        env["ZABOT_DATA_DIR"] = data_dir
        res = subprocess.run(
            [zabotctl, "run", "start", cfg_path, "--run-id", "cascade-1", "--accept-unsandboxed"],
            env=env, capture_output=True, text=True, timeout=60,
        )
        if res.returncode != 0:
            log_path = os.path.join(data_dir, "runs", "cascade-1", "logs", "orchestrator-orch.log")
            log_txt = open(log_path, encoding="utf-8").read() if os.path.exists(log_path) else "(no log)"
            raise AssertionError(f"rc={res.returncode}\nstdout={res.stdout}\nstderr={res.stderr}\norch_log={log_txt}")

        journal = os.path.join(data_dir, "runs", "cascade-1", "journal.jsonl")
        with open(journal, encoding="utf-8") as f:
            events = [json.loads(line) for line in f if line.strip()]
        types = [e.get("type") for e in events]
        assert "router.decision_recorded" in types, types
        assert "router.escalated" in types, types
        esc = next(e for e in events if e.get("type") == "router.escalated")
        assert esc["payload"]["from_profile"] == "w-free", esc
        assert esc["payload"]["to_profile"] == "w-sonnet", esc
        assert "from_effort" in esc["payload"] and "to_effort" in esc["payload"], esc
        print("[ok] economic cascade escalated w-free@max -> w-sonnet@max and passed verify")

        # Validate calibrate + savings CLI against the real run journal.
        cal = subprocess.run([zabotctl, "--lang", "en", "auto", "calibrate", journal],
                             env=env, capture_output=True, text=True, check=True)
        assert "Calibration complete" in cal.stdout, cal.stdout
        sav = subprocess.run([zabotctl, "--lang", "en", "auto", "savings", "--json"],
                             env=env, capture_output=True, text=True, check=True)
        so = json.loads(sav.stdout)
        assert so["decisions"] >= 1, so
        assert so["escalations"] >= 1, so
        assert len(so["outcomes"]) >= 1, so
        print(f"[ok] auto calibrate + savings verified: decisions={so['decisions']} escalations={so['escalations']}")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--zabotctl", required=True)
    args = parser.parse_args()
    repo = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    validate_catalog_schema(os.path.join(repo, "docs", "benchmarks", "model-catalog.json"))
    test_catalog_sync_and_auto_cli(args.zabotctl)
    test_economic_cascade_end_to_end(args.zabotctl)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
