# Architecture decision records (ADR)

One decision per file, numbered and **immutable once accepted**. To change a decision, create a new ADR that supersedes it and mark the old one as `superseded`.

| ADR | Title | Status | Date |
|---|---|---|---|
| [0001](0001-split-ui-and-zabotd.md) | Split the UI and the core (`zabotd`) in two steps | accepted | 2026-12-18 |
| [0002](0002-technical-identity-and-data.md) | Own technical identity and read-only import from 0.6.x | accepted | 2026-12-18 |
| [0003](0003-default-sandbox-and-distribution.md) | Mandatory sandbox by default; official deb and RPM | accepted | 2026-12-18 |
| [0004](0004-native-agents-only.md) | Native agents only, via ACP | accepted | 2026-12-18 |
| [0005](0005-rotation-and-fast-interaction.md) | Rotation and fast interaction between agents | accepted | 2026-12-18 |
| [0006](0006-ipc-json-rpc-uds.md) | JSON-RPC 2.0 IPC over a Unix socket | accepted | 2026-12-18 |
| [0007](0007-sqlite-single-writer.md) | SQLite with a single writer, outbox and per-module migrations | accepted | 2026-12-18 |
| [0008](0008-worktree-per-task.md) | Git worktree per task, checkpoints and CAS merge | accepted | 2026-12-18 |
| [0009](0009-mcp-gateway-in-core.md) | MCP gateway in the core | accepted | 2026-12-18 |
| [0010](0010-continuous-goals.md) | Continuous goal: autonomous loop driven by an instruction file | accepted | 2026-12-18 |
| [0011](0011-english-documentation.md) | English documentation; product UI stays PT-BR | accepted | 2026-12-18 |
| [0012](0012-asynchronous-goal-lanes.md) | Asynchronous lanes in the continuous-goal engine (amends ADR-0010, item 3) | accepted | 2026-12-19 |
| [0013](0013-paired-goal-measurement.md) | Paired measurement in the continuous-goal engine: candidate and reference on the same random inputs (opt-in) | accepted | 2026-12-19 |
| [0014](0014-verify-repair-turn.md) | Repair turn for a candidate that improves the metric but fails verification (opt-in; amends ADR-0010, item 3) | accepted | 2026-12-19 |
| [0015](0015-dynamic-graph-orchestrator-and-acp-facade.md) | Dynamic graph orchestrator and single-agent ACP facade brought forward from F1/F2 | accepted | 2026-12-20 |
| [0016](0016-enterprise-security-store-daemon-and-i18n.md) | Enterprise security, transactional SQLite store, zabotd daemon, and PT/EN i18n | accepted | 2026-12-20 |
| [0017](0017-benchmark-driven-auto-routing-and-economic-cascade.md) | Benchmark-driven Auto model router and economic cascade | accepted | 2026-12-20 |
| [0018](0018-effort-aware-auto-routing.md) | Effort-aware scoring and escalation in the Auto model router | accepted | 2026-12-21 |
| [0019](0019-benchmark-harmonization-and-effort-discovery.md) | Cross-benchmark scale harmonization, source trust weights, and automatic effort discovery | accepted | 2026-12-21 |
| [0020](0020-full-enterprise-hardening-scm-and-ui-extensions.md) | Full enterprise hardening, telemetry v4 effort decay, signed catalogs, SCM, SSH daemon tunnel, and UI extension readiness | accepted | 2026-12-21 |
| [0021](0021-social-media-publishing.md) | Social media module where agents draft and only the core publishes, after owner approval | accepted | 2026-12-21 |
| [0022](0022-dev-mode-projects-sessions-and-team.md) | Dev mode made of projects and sessions, commanded by the orchestrator through a team of models | accepted | 2026-12-22 |
| [0023](0023-disposable-workspaces-and-cleanup.md) | Disposable workspaces, no local branches, and automatic cleanup after a verified delivery (amends ADR-0008) | accepted | 2026-12-22 |
| [0024](0024-single-project-memory.md) | One memory per project, kept by ai-memory and written only by the core | accepted | 2026-12-22 |
| [0025](0025-github-account-and-broker.md) | GitHub account connected to Zabot, with the core as the only holder of the token | accepted | 2026-12-22 |
| [0026](0026-account-spaces.md) | Account spaces that let two logins of the same agent work side by side | accepted | 2026-12-22 |
| [0027](0027-dynamic-rsi-loop-and-model-pool.md) | Dynamic RSI metric-seeking orchestration loop and declarative multi-provider model pool | accepted | 2026-12-30 |
| [0028](0028-rsi-scientific-research-module.md) | RSI scientific research module grounded in Google DeepMind papers with Stage-3 counterproof | accepted | 2026-12-31 |

Template: [0000-template.md](0000-template.md). Possible statuses: `proposed`, `accepted`, `superseded`, `rejected`.
