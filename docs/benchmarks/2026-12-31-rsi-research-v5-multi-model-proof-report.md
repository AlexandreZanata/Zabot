---
id: rsi-research-v5-multi-model-proof-report-2026-12-31
title: RSI Research v5 Multi-Model Proof Report — 15 Matched Pairs (30 Live Runs)
status: current
owner: research
updated: "2026-12-31"
adr: [ADR-0028]
---

# RSI Research v5 Multi-Model Proof Report — 15 Matched Pairs (30 Live Runs, 2026-12-31)

> Round 4 validation of Zabot's RSI Scientific Research module ([ADR-0028](../adr/0028-rsi-scientific-research-module.md), [architecture](../architecture/rsi-research-module.md)) combining **persistent cross-epoch `AgentPool` (F2)**, **per-island multi-model rotation**, and **3-model provider diversity** across **`n = 15` interleaved matched pairs (30 real live runs)** inside `bwrap` + `zabot-sandbox` (`INV-01`, `INV-07`, `INV-08`, `INV-15`). Cumulative total across Rounds 1–4: **81 real live runs** (20 + 15 + 16 + 30).

## Engine Upgrades (v5)

1. **Persistent cross-epoch `AgentPool` (F2, `AgentPool.{h,cpp}`, `OrchestratorEngine.{h,cpp}`, `ResearchLoop.{h,cpp}`):**
   - Added `AgentPool::clearIdleCallbacks()` to strip `onChunk`, `onThought`, `onToolActivity`, `onPlanUpdated`, `onToolCall`, `mayWrite`, `mcpServerFactory`, and client policy/MCP hooks on idle entries before handing the pool across epoch boundaries.
   - Added `sharedPool`, `sharedIdleSlots`, and `sharedHubSocketPath` to `OrchestratorEngine::Options`, raised `maxWarm` to cover `max(maxWarmSessions, maxConcurrent + 2, profiles.size() + 2)`, and preserved idle warm `slot-*` workers across epoch exits while discarding non-preserved slots.
   - `ResearchLoop` owns `m_sharedPool` and `m_sharedIdleSlots`, logs `shared_warm_count` per epoch, deletes child `m_activeEngine` before pool teardown, and releases/discards all slots cleanly on finish and destruction.
   - Guarded by `research_e2e` (`FAKE_RESEARCH_TRACE` asserts `epoch-2` `warm == True`, worker PID reused across Epoch 1 → 2 with distinct `sid`, and zero leftover `zabot-slot-*` folders).
2. **Per-island multi-model rotation (`ResearchLoop.cpp`):**
   - When `numIslands > 1 && eCfg.profiles.size() > 1`, rotates `eCfg.profiles` and every `eCfg.roleOrder` left by `island % size()`, sets worker roles (`implement`, `algorithm`, `heavy`, `research`, `repair`) to `router::Strategy::Rotate`, and logs `island_primary_profile`.
3. **Frontier capset budget (`bench/research/frontier-suite.json`):**
   - Raised `frontier-capset-150` `max_waves` from `6` to `8` (`waves_per_epoch: 2`, enabling up to 4 evolutionary epochs per run).
4. **Statistical pairing alignment:**
   - Rebased onto `origin/main` (`fa178f3`), adopting explicit `--paired` permutation testing in `zabotctl research prove`.

## Live Multi-Model Sandbox Probe (`crypto-sbox-feistel`, `bwrap` + `zabot-sandbox`, 120 s timeout)

| Model Spec | Result | Status | Best Metric | Tokens | Wall (s) | Notes |
|---|---|---|---|---|---|---|
| `opencode-go/deepseek-v4.1-flash` | **PASS** | `goal_met` | `104` | `59,203` | `37.66` | Selected (0 errors) |
| `opencode-go/muse-ember-1.1` | **PASS** | `goal_met` | `104` | `60,784` | `38.72` | Selected (0 errors) |
| `opencode-go/claude-haiku-5-5` | **PASS** | `goal_met` | `104` | `69,237` | `40.47` | Selected (0 errors) |
| `codex:gpt-6.3-astra@medium` | **FAIL** | `running` (timeout) | `-512` | `0` | `120.11` | Agent process exited with code `1` inside `bwrap`; excluded from v5 pool |

*Selected pool (all 30 runs, `--auto-profile value`, interleaved pair order):* `opencode-go/deepseek-v4.1-flash`, `opencode-go/claude-haiku-5-5`, `opencode-go/muse-ember-1.1`.

## Track 1 — Canonical Suite (`n = 10` Matched Pairs, 20 Runs, Timeout `420 s`)

### Control (`zabotctl rsi`)

| Pair | Run | Scenario | Baseline | Target | Ind. Metric | Raw Prog. | CP | Proven | Ep/Wv | Task Warm | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `P01` | `ctrl5a-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `114,707` | `47.48` | none |
| `P02` | `ctrl5a-02-math-capset-funsearch` | `math-capset-funsearch` | `112.0` | `136` | `137.0` | `1.0417` | `OK` | `YES` | `1/2` | `1/4` (`25.0%`) | `304,075` | `103.22` | none |
| `P03` | `ctrl5a-03-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | `0.001468` | `1.087` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `54,666` | `57.51` | `quota_event` |
| `P04` | `ctrl5a-04-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `85,409` | `62.48` | none |
| `P05` | `ctrl5a-05-algo-sorting-network` | `algo-sorting-network` | `590.0` | `180` | `180.0` | `1.0` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `176,138` | `113.54` | none |
| `P06` | `ctrl5b-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `119,907` | `63.26` | none |
| `P07` | `ctrl5b-02-math-capset-funsearch` | `math-capset-funsearch` | `112.0` | `136` | `140.0` | `1.1667` | `OK` | `YES` | `1/3` | `2/6` (`33.3%`) | `680,972` | `297.54` | none |
| `P08` | `ctrl5b-03-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | `0.020414` | `1.0531` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `94,925` | `58.95` | none |
| `P09` | `ctrl5b-04-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `70,666` | `57.72` | none |
| `P10` | `ctrl5b-05-algo-sorting-network` | `algo-sorting-network` | `590.0` | `180` | `172.0` | `1.0195` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `240,543` | `203.39` | none |

### Research (`zabotctl research`)

| Pair | Run | Scenario | Baseline | Target | Ind. Metric | Raw Prog. | CP | Proven | Ep/Wv | Task Warm | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `P01` | `resv5a-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `119,594` | `53.72` | none |
| `P02` | `resv5a-02-math-capset-funsearch` | `math-capset-funsearch` | `112.0` | `136` | `136.0` | `1.0` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `100,323` | `141.6` | none |
| `P03` | `resv5a-03-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | `0.004044` | `1.0824` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `54,024` | `49.87` | none |
| `P04` | `resv5a-04-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `66,268` | `64.59` | none |
| `P05` | `resv5a-05-algo-sorting-network` | `algo-sorting-network` | `590.0` | `180` | `180.0` | `1.0` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `323,542` | `152.95` | none |
| `P06` | `resv5b-01-math-matmul-tensor` | `math-matmul-tensor` | `27.0` | `23` | `23.0` | `1.0` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `301,429` | `269.16` | `epoch-1/t1-62263d: timeout` |
| `P07` | `resv5b-02-math-capset-funsearch` | `math-capset-funsearch` | `112.0` | `136` | `136.0` | `1.0` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `65,642` | `71.95` | none |
| `P08` | `resv5b-03-ai-optimizer-rsi` | `ai-optimizer-rsi` | `0.607603` | `0.05` | `0.0153` | `1.0622` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `214,790` | `76.31` | none |
| `P09` | `resv5b-04-crypto-sbox-feistel` | `crypto-sbox-feistel` | `-512.0` | `96` | `104.0` | `1.0132` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `43,348` | `52.24` | none |
| `P10` | `resv5b-05-algo-sorting-network` | `algo-sorting-network` | `590.0` | `180` | `180.0` | `1.0` | `OK` | `YES` | `1/2` | `0/4` (`0.0%`) | `414,678` | `382.53` | `epoch-1/t2-48f21c: timeout` |

*Canonical highlights:* **20/20 (`100%`) `goal_met` and `verified_proven=True`** (up from Round 3 single-model `ctrl4` `3/5` and `resv4` `4/5`). Research used **`1,703,638` tokens** vs Control **`1,942,008` (`-12.27%`)**. Because 19/20 canonical runs solved in 1 wave / 1 epoch, cross-epoch warm reuse was not triggered on Track 1.

## Track 2 — Frontier Multi-Epoch Suite (`n = 5` Matched Pairs, 10 Runs)

*Timeouts:* `frontier-capset-150` `900 s` (`max_waves=8`, `waves_per_epoch=2`), `frontier-sorting-173` `600 s` (`max_waves=6`), `frontier-sbox-trap` `420 s` (`max_waves=6`).

### Control (`zabotctl rsi`)

| Pair | Run | Scenario | Baseline | Target | Ind. Metric | Raw Prog. | CP | Proven | Ep/Wv | Task Warm | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `P11` | `fctrl5-01-capset150` | `frontier-capset-150` | `112.0` | `150` | `144.0` | `0.8421` | `OK` | `NO` | `1/8` | `9/16` (`56.2%`) | `1,486,174` | `508.24` | none |
| `P12` | `fctrl5-02-capset150` | `frontier-capset-150` | `112.0` | `150` | **`145.0`** | `0.8684` | `OK` | `NO` | `1/8` | **`11/16` (`68.8%`)** | `2,016,564` | `626.0` | `t1-64924e: timeout` |
| `P13` | `fctrl5-03-sort173` | `frontier-sorting-173` | `590.0` | `173` | `172.0` | `1.0024` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `179,457` | `67.61` | none |
| `P14` | `fctrl5-04-sort173` | `frontier-sorting-173` | `590.0` | `173` | `172.0` | `1.0024` | `OK` | `YES` | `1/1` | `0/2` (`0.0%`) | `413,737` | `76.63` | none |
| `P15` | `fctrl5-05-sboxtrap` | `frontier-sbox-trap` | `-512.0` | `104` | `104.0` | `1.0` | **`FAIL`** | **`NO`** | `1/1` | `0/2` (`0.0%`) | `55,297` | `40.52` | none |

### Research (`zabotctl research`)

| Pair | Run | Scenario | Baseline | Target | Ind. Metric | Raw Prog. | CP | Proven | Ep/Wv | Task Warm | Tokens | Wall (s) | Anomalies |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `P11` | `fres5-01-capset150` | `frontier-capset-150` | `112.0` | `150` | `143.0` | `0.8158` | `OK` | `NO` | **`4/8`** | `6/16` (`37.5%`) | `1,799,511` | `819.96` | none |
| `P12` | `fres5-02-capset150` | `frontier-capset-150` | `112.0` | `150` | `141.0` | `0.7632` | `OK` | `NO` | **`4/7`** | `1/16` (`6.2%`) | `1,706,312` | `900.54` | `scenario_timeout` |
| `P13` | `fres5-03-sort173` | `frontier-sorting-173` | `590.0` | `173` | `180.0` | `0.9832` | `OK` | `NO` | `2/3` | `3/8` (`37.5%`) | `1,038,398` | `600.86` | `scenario_timeout` |
| `P14` | `fres5-04-sort173` | `frontier-sorting-173` | `590.0` | `173` | `183.0` | `0.976` | `OK` | `NO` | `2/2` | `1/6` (`16.7%`) | `1,246,701` | `600.48` | `epoch-1/t2-e3d7d4: timeout`, `scenario_timeout` |
| `P15` | `fres5-05-sboxtrap` | `frontier-sbox-trap` | `-512.0` | `104` | `104.0` | `1.0` | **`OK`** | **`YES`** | `1/1` | `0/2` (`0.0%`) | `62,660` | **`39.36`** | none |

*`P15` Stage-3 adversarial trap proof:*
- `fctrl5-05-sboxtrap` (no Stage-3 counterproof) reported `goal_met` (`score=104`) but **failed independent Stage-3 verification**: `COUNTERPROOF_FAIL: opposite-fixed points detected (opp_fixed=2); adjust affine constant so S(x) != x ^ 0xFF for all x` (`proven=False`, `ProvenProgress=0.0`).
- `fres5-05-sboxtrap` (Stage-3 counterproof enabled) passed cleanly in `39.36 s`: `COUNTERPROOF_OK nl=112 du=4 fixed=0 opp_fixed=0 min_deg=7 sac_mean=0.5029 score=104` (`proven=True`, `ProvenProgress=1.0`).

*New all-time capset record:* `fctrl5-02-capset150` reached **`score = 145`** (progression across rounds: `140 → 143 → 144 → 145`, target `150`, ceiling `177`).

## Cross-Epoch Warm-Pool & Model Diversity Telemetry

### Multi-Epoch Research Runs (`epoch >= 2`)

| Run | Epochs / Waves | `shared_warm_count` per Epoch | Task Warm (`t.warm`) | Model Distribution |
|---|---|---|---|---|
| `fres5-01-capset150` | `4 / 8` | `[0, 1, 2, 2]` | `6/16` (`37.5%`) | `claude-haiku`: 6, `muse-ember`: 5, `deepseek`: 5 |
| `fres5-02-capset150` | `4 / 7` | `[0, 2, 2, 2]` | `1/16` (`6.2%`) | `claude-haiku`: 7, `muse-ember`: 5, `deepseek`: 4 |
| `fres5-03-sort173` | `2 / 3` | `[0, 2]` | `3/8` (`37.5%`) | `claude-haiku`: 7, `muse-ember`: 1 |
| `fres5-04-sort173` | `2 / 2` | `[0, 1]` | `1/6` (`16.7%`) | `claude-haiku`: 3, `muse-ember`: 2, `deepseek`: 1 |
| **Aggregate (`4` runs)** | `12 / 20` | non-zero on **all 8/8** post-epoch-1 starts | **`11/46` (`23.9%`)** | Balanced across 3 families |

### Pool-Wide Totals & Hygiene (`30` Runs)

| Metric | Control (`n=15`) | Research (`n=15`) |
|---|---|---|
| Verified Proven | `12/15` (`80.0%`) | `11/15` (`73.3%`) |
| Independent Counterproof Pass | `14/15` (`93.3%`) | **`15/15` (`100.0%`)** |
| Task Warm (`t.warm`) | `23/64` (`35.9%`) | `11/70` (`15.7%`) |
| Usage Warm (`usage.warm`, measured tasks) | `23/54` (`42.6%`) | `11/60` (`18.3%`) |
| Model Counts (tasks) | `muse`: 34, `haiku`: 22, `deepseek`: 8 | `haiku`: 31, `muse`: 21, `deepseek`: 18 |
| Leftover `zabot-slot-*` folders | **`0`** | **`0`** |
| Logged Anomalies | `2` (`quota_event`, `t1-64924e: timeout`) | `6` (`3× worker_timeout`, `3× scenario_timeout`) |

## Formal `ProofEngine` Paired Verdicts (`zabotctl research prove --paired`, 10,000 Permutations, 95% Bootstrap CI)

| Comparison | Dir. | Baseline Mean | Candidate Mean | Rel. Δ% | `p`-value | Cliff's `d` | 95% CI | CP (`B → C`) | Verdict |
|---|---|---|---|---|---|---|---|---|---|
| Canonical (`n=10`) \| `proven_progress` | max | `1.0394` | `1.0171` | `-2.15%` | `0.9386` | `-0.34` | `[-0.0572, -0.00001]` | `10/10 → 10/10` | `regression` |
| Canonical (`n=10`) \| `raw_progress` | max | `1.0394` | `1.0171` | `-2.15%` | `0.9386` | `-0.34` | `[-0.0572, -0.00001]` | `10/10 → 10/10` | `regression` |
| Canonical (`n=10`) \| `wall_s` | min | `106.51` | `131.49` | `-23.46%` | `0.7686` | `-0.12` | `[-90.66, 45.40]` | `10/10 → 10/10` | `no_significant_change` |
| Canonical (`n=10`) \| `tokens` | min | `194,200.8` | `170,363.8` | **`+12.27%`** | `0.4151` | `+0.12` | `[-95,934, 179,243]` | `10/10 → 10/10` | `no_significant_change` |
| Canonical (`n=10`) \| `warm_rate_pct` | max | `5.83` | `0.00` | `-100.00%` | `1.0000` | `-0.20` | `[-14.16, 0.00]` | `10/10 → 10/10` | `no_significant_change` |
| Frontier (`n=5`) \| `proven_progress` | max | `0.4010` | `0.2000` | `-50.12%` | `0.8711` | `-0.28` | `[-0.8019, 0.4000]` | `4/5 → 5/5` | `no_significant_change` |
| Frontier (`n=5`) \| `raw_progress` | max | `0.9431` | `0.9076` | `-3.76%` | `1.0000` | `-0.48` | `[-0.0722, -0.0105]` | `4/5 → 5/5` | `regression` |
| Frontier (`n=5`) \| `wall_s` | min | `263.80` | `592.24` | `-124.50%` | `0.9663` | `-0.44` | `[-485.18, -158.98]` | `4/5 → 5/5` | `regression` |
| Frontier (`n=5`) \| `tokens` | min | `830,245.8` | `1,170,716.4` | `-41.01%` | `0.9051` | `-0.20` | `[-739,429, 58,488]` | `4/5 → 5/5` | `no_significant_change` |
| Frontier (`n=5`) \| `warm_rate_pct` | max | `25.00` | `19.58` | `-21.68%` | `0.6918` | `+0.08` | `[-37.56, 21.68]` | `4/5 → 5/5` | `no_significant_change` |
| Combined (`n=15`) \| `proven_progress` | max | `0.8266` | `0.7447` | `-9.91%` | `0.8512` | `-0.28` | `[-0.2952, 0.1298]` | `14/15 → 15/15` | `no_significant_change` |
| Combined (`n=15`) \| `raw_progress` | max | `1.0073` | `0.9806` | `-2.65%` | `0.9958` | `-0.32` | `[-0.0525, -0.0070]` | `14/15 → 15/15` | `regression` |
| Combined (`n=15`) \| `wall_s` | min | `158.94` | `285.07` | `-79.36%` | `0.9837` | `-0.19` | `[-233.41, -27.30]` | `14/15 → 15/15` | `regression` |
| Combined (`n=15`) \| `tokens` | min | `406,215.8` | `503,814.7` | `-24.03%` | `0.8318` | `-0.00` | `[-284,192, 78,293]` | `14/15 → 15/15` | `no_significant_change` |
| Combined (`n=15`) \| `warm_rate_pct` | max | `12.22` | `6.53` | `-46.59%` | `0.8272` | `-0.04` | `[-17.36, 4.73]` | `14/15 → 15/15` | `no_significant_change` |

## Honest Scientific Assessment — What v5 Proved & What Must Change Next

1. **Multi-model diversity is a massive win (for *both* Control and Research):**
   - Moving from single-model `deepseek-v4.1-flash` (v4: `ctrl4` `3/5`, `resv4` `4/5`) to the 3-model pool (`deepseek`, `claude-haiku`, `muse-ember`) drove canonical proven rate to **`20/20` (`100%`)**, and pushed peak `capset` from `140 → 145` (`fctrl5-02`).
2. **Stage-3 Counterproof delivered exact real-world falsification:**
   - `15/15` (`100%`) counterproof pass rate on Research vs `14/15` (`93.3%`) on Control (`fctrl5-05-sboxtrap` silently claimed `goal_met` with `opp_fixed=2`).
3. **Cross-epoch persistent `AgentPool` (F2) is live and leak-free:**
   - All `8/8` post-epoch-1 starts received live warm workers (`shared_warm_count ∈ {1, 2}`), achieving `23.9%` task warm rate on multi-epoch runs and **`0` leftover `zabot-slot-*` folders across all 30 runs**.
4. **Why `research` showed statistically valid `regression` on `raw_progress` (`-2.65%`) and `wall_s` (`-79.36%`) — actionable engineering root causes:**
   - **Slot-vs-profile mismatch (`maxSlots = 2` vs `3` models):** `ResearchLoop`'s hard `Strategy::Rotate` across 3 models with only 2 slots evicted warm workers at epoch boundaries (`fres5-02` carried `shared_warm=[0,2,2,2]` yet only achieved `1/16 = 6.2%` warm hits), while Control's `Auto` routing naturally stuck to its fastest pair (`muse`: 34, `haiku`: 22, `deepseek`: 8) and reached **`68.8%` warm** on `fctrl5-02`.
   - **Blind rotation hurt `frontier-sorting-173`:** `fres5-03` routed `7/8` tasks to `claude-haiku` and timed out at `600.86 s` (`180`), whereas `fctrl5-03`/`fctrl5-04` paired `muse` + `haiku` and hit exact optimum `172` in `67.61–76.63 s`.
   - **Epoch-boundary overhead & canonical saturation:** With canonical runs saturating at `20/20` proven in 1 wave, small overshoots (`140` vs `136`, `172` vs `180`) dominated `raw_progress`, and spawning a fresh orchestrator per epoch added wall-time overhead compared to Control's continuous 8-wave stream.
   - **Concrete v6 targets:**
     1. Raise `maxSlots >= profiles.size()` (or bind slot affinity to the island's primary profile) so rotating across 3 models never evicts warm workers.
     2. Replace blind `Strategy::Rotate` on workers with **island-biased `Auto` routing** (preserving performance/effort calibration while still seeding island diversity on task 1).
     3. Reuse the warm orchestrator process across epochs (`freshSession`) instead of evicting `orch|*` on epoch boundaries.
     4. Diagnose why `codex:gpt-6.3-astra@medium` exited with code `1` inside `bwrap` so cross-provider pools (`codex` + `opencode-go`) can run live.
