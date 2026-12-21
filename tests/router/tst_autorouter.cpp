#include <QtTest>

#include "core/orchestrator/OrchestratorConfig.h"
#include "core/router/AgentRouter.h"
#include "core/router/CatalogSignature.h"
#include "core/router/CatalogSync.h"
#include "core/router/ModelCatalog.h"
#include "core/router/ModelScoringEngine.h"
#include "core/router/QuotaFeed.h"
#include "core/store/Database.h"
#include "core/store/Migrator.h"
#include "core/store/ModelTelemetryStore.h"
#include "core/store/StoreWriter.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

using namespace zabot::router;

class AutoRouterTest : public QObject
{
    Q_OBJECT

private:
    static ModelCatalog loadRepoCatalog()
    {
        ModelCatalog cat;
        const QString p = ModelCatalog::bundledCatalogPath();
        QString err;
        if (!cat.loadFromFile(p, &err))
            qFatal("Failed to load bundled catalog (%s): %s", qPrintable(p), qPrintable(err));
        return cat;
    }

    static QList<ProfileEntry> sampleProfiles()
    {
        auto mk = [](const QString &id, const QString &agent, const QString &model, const QString &effort = QString()) {
            ProfileEntry e;
            e.profile.id = id;
            e.profile.agent = agent;
            e.profile.model = model;
            e.profile.effort = effort;
            e.profile.command = QStringLiteral("true");
            return e;
        };
        return {
            mk(QStringLiteral("oc-free"), QStringLiteral("opencode"), QStringLiteral("opencode/deepseek-v4.1-flash-free")),
            mk(QStringLiteral("oc-go"), QStringLiteral("opencode-go"), QStringLiteral("opencode-go/deepseek-v4.1-flash")),
            mk(QStringLiteral("oc-muse-go"), QStringLiteral("opencode-go"), QStringLiteral("opencode-go/muse-ember-1.1")),
            mk(QStringLiteral("oc-flint"), QStringLiteral("opencode"), QStringLiteral("opencode/flint-v1.1-free")),
            mk(QStringLiteral("oc-iceman"), QStringLiteral("opencode"), QStringLiteral("opencode/iceman-free")),
            mk(QStringLiteral("cl-haiku"), QStringLiteral("opencode-go"), QStringLiteral("opencode-go/claude-haiku-5-5")),
            mk(QStringLiteral("cl-sonnet"), QStringLiteral("claude-agent"), QStringLiteral("claude-agent/sonnet")),
            mk(QStringLiteral("gem-helium"), QStringLiteral("gemini"), QStringLiteral("gemini/gemini-helium"), QStringLiteral("xhigh")),
        };
    }

private slots:
    void catalogLoadResolveAndMerge()
    {
        ModelCatalog cat = loadRepoCatalog();
        QVERIFY(cat.models().size() >= 15);

        const ModelEntry *freeM = cat.resolve(QStringLiteral("opencode"), QStringLiteral("opencode/deepseek-v4.1-flash-free"));
        const ModelEntry *goM = cat.resolve(QStringLiteral("opencode-go"), QStringLiteral("opencode-go/deepseek-v4.1-flash"));
        const ModelEntry *haiku = cat.resolve(QStringLiteral("opencode-go"), QStringLiteral("opencode-go/claude-haiku-5-5"));
        const ModelEntry *sonnet = cat.resolve(QStringLiteral("claude-agent"), QStringLiteral("claude-agent/sonnet"));
        const ModelEntry *helium = cat.resolve(QStringLiteral("gemini"), QStringLiteral("gemini-helium"));
        QVERIFY(freeM && goM && haiku && sonnet && helium);
        QCOMPARE(freeM->id, QStringLiteral("deepseek-v4.1-flash-free"));
        QCOMPARE(goM->id, QStringLiteral("deepseek-v4.1-flash-go"));
        QCOMPARE(freeM->billing.mode, QStringLiteral("free"));
        QCOMPARE(goM->billing.mode, QStringLiteral("subscription"));
        QCOMPARE(helium->defaultEffort, QStringLiteral("xhigh"));
        QVERIFY(helium->effortOverrides.contains(QStringLiteral("high")));
        QVERIFY(haiku->effortOverrides.contains(QStringLiteral("medium")));
        QVERIFY(std::abs(haiku->effortOverrides.value(QStringLiteral("medium")).benchmarks.value(QStringLiteral("aa_intelligence")) - 0.34) < 1e-6);

        // Merge Artificial Analysis v2 response (must keep attribution and preserve free mode).
        const QByteArray aaPayload = R"({
            "data": [
                {
                    "slug": "deepseek-v4.1-flash-free",
                    "name": "DeepSeek V4.1 Flash",
                    "model_creator": { "slug": "deepseek", "name": "DeepSeek" },
                    "evaluations": {
                        "artificial_analysis_intelligence_index": 41.0,
                        "artificial_analysis_coding_index": 58.0
                    },
                    "pricing": { "price_1m_input_tokens": 0.2, "price_1m_output_tokens": 0.8 },
                    "median_output_tokens_per_second": 165.0,
                    "median_time_to_first_token_seconds": 0.45
                }
            ]
        })";
        QString err;
        QCOMPARE(cat.mergeArtificialAnalysisV2(QJsonDocument::fromJson(aaPayload),
                                               QStringLiteral("http://mock/models"),
                                               QStringLiteral("2026-12-21"), &err), 1);
        const ModelEntry *updated = cat.findById(QStringLiteral("deepseek-v4.1-flash-free"));
        QVERIFY(updated);
        QVERIFY(std::abs(updated->benchmarks.value(QStringLiteral("aa_intelligence")) - 0.41) < 1e-6);
        QCOMPARE(updated->billing.mode, QStringLiteral("free"));
        QCOMPARE(updated->speed.outputTps, 165.0);
        QCOMPARE(updated->speed.ttftMs, 450.0);
        QVERIFY(cat.allAttributions().join('\n').contains(QStringLiteral("Artificial Analysis")));
    }

    void effortModelingOverridesAndNormalization()
    {
        ModelCatalog cat = loadRepoCatalog();
        ModelScoringEngine eng;
        eng.setCatalog(cat);

        const ModelEntry *ds = cat.findById(QStringLiteral("deepseek-v4.1-flash-go"));
        const ModelEntry *haiku = cat.findById(QStringLiteral("claude-haiku-5.5"));
        QVERIFY(ds && haiku);

        // DeepSeek V4.1 Flash benchmarked at `max`: lower efforts must reduce Q, cost, and time.
        const double qLow = eng.rolePriorQuality(ds, QStringLiteral("terminal"), QStringLiteral("low"));
        const double qMax = eng.rolePriorQuality(ds, QStringLiteral("terminal"), QStringLiteral("max"));
        const double cLow = eng.effectiveCost(ds, QStringLiteral("oc-go"), 1.0, QStringLiteral("low"));
        const double cMax = eng.effectiveCost(ds, QStringLiteral("oc-go"), 1.0, QStringLiteral("max"));
        const double tLow = ModelScoringEngine::effectiveTimeSeconds(ds, 0.0, QStringLiteral("low"));
        const double tMax = ModelScoringEngine::effectiveTimeSeconds(ds, 0.0, QStringLiteral("max"));
        QVERIFY(qLow < qMax);
        QVERIFY(cLow < cMax);
        QVERIFY(tLow < tMax);

        // Exact published effort override wins over relative curve (Haiku 5.5: medium=0.34, max=0.43).
        const double hMed = eng.rolePriorQuality(haiku, QStringLiteral("research"), QStringLiteral("medium"));
        const double hMax = eng.rolePriorQuality(haiku, QStringLiteral("research"), QStringLiteral("max"));
        QVERIFY(std::abs(hMed - 0.34) < 1e-6);
        QVERIFY(std::abs(hMax - 0.43) < 1e-6);
    }

    void benchmarkHarmonizationAndTrustWeights()
    {
        ModelCatalog cat = loadRepoCatalog();
        QVERIFY(!cat.benchmarkScales().isEmpty());

        AgentRouter router;
        router.setProfiles(sampleProfiles());
        router.scoringEngine().setCatalog(cat);

        // Under Performance with harmonization + trust weights, independent frontier Sonnet 5.5 & Gemini Helium
        // MUST outrank vendor-reported flint-v1.1-free (0.742 raw SWE-bench) and subq-savant-1.4-free (0.68 raw).
        AutoConfig ac;
        ac.profile = AutoProfile::Performance;
        ac.harmonizeBenchmarks = true;
        ac.allowedModels = { QStringLiteral("oc-flint"), QStringLiteral("cl-sonnet"), QStringLiteral("gem-helium"),
                             QStringLiteral("oc-go"), QStringLiteral("cl-haiku") };
        router.setAutoConfig(ac);

        const RoutingDecision dImpl = router.selectDetailed({ QStringLiteral("implement"), 0, {}, {}, {}, {}, Strategy::Auto });
        QVERIFY(dImpl.found);
        QVERIFY2(dImpl.selectedProfile == QLatin1String("gem-helium") || dImpl.selectedProfile == QLatin1String("cl-sonnet"),
                 qPrintable(dImpl.selectedProfile));
        QVERIFY(dImpl.trustWeight > 0.90);
        QVERIFY(dImpl.rawPrior < dImpl.qPrior); // AA v5.1 0.54/0.55 harmonizes up toward ~0.85+!

        // Flint v1.1 has no configurable effort (["default"]) -> must produce exactly 1 candidate entry!
        int flintCandidates = 0;
        for (const CandidateScore &cs : dImpl.ranking) {
            if (cs.profileId == QLatin1String("oc-flint")) {
                ++flintCandidates;
                QCOMPARE(cs.effort, QStringLiteral("default"));
                QVERIFY(std::abs(cs.trustWeight - 0.72) < 1e-6);
            }
        }
        QCOMPARE(flintCandidates, 1);

        // JSON receipt exposes raw_prior and trust_weight.
        const QJsonObject j = dImpl.toJson();
        QVERIFY(j.contains(QStringLiteral("raw_prior")));
        QVERIFY(j.contains(QStringLiteral("trust_weight")));
    }

    void scoringProfilesAllowlistAndEffortSelection()
    {
        AgentRouter router;
        router.setProfiles(sampleProfiles());
        router.scoringEngine().setCatalog(loadRepoCatalog());

        // Performance selects strong model at max/high effort.
        AutoConfig acPerf;
        acPerf.profile = AutoProfile::Performance;
        acPerf.allowedModels = { QStringLiteral("oc-go"), QStringLiteral("cl-haiku"), QStringLiteral("cl-sonnet") };
        router.setAutoConfig(acPerf);
        const RoutingDecision dPerf = router.selectDetailed({ QStringLiteral("research"), 0, {}, {}, {}, {}, Strategy::Auto });
        QVERIFY(dPerf.found);
        QCOMPARE(dPerf.selectedProfile, QStringLiteral("cl-sonnet"));
        QVERIFY(dPerf.selectedEffort == QLatin1String("max") || dPerf.selectedEffort == QLatin1String("xhigh"));

        // Fastest prefers minimal/low effort over max for the same subscription pool.
        AutoConfig acFast;
        acFast.profile = AutoProfile::Fastest;
        acFast.allowedModels = { QStringLiteral("oc-go"), QStringLiteral("cl-haiku") };
        router.setAutoConfig(acFast);
        const RoutingDecision dFast = router.selectDetailed({ QStringLiteral("terminal"), 0, {}, {}, {}, {}, Strategy::Auto });
        QVERIFY(dFast.found);
        QVERIFY(dFast.selectedEffort == QLatin1String("none")
                || dFast.selectedEffort == QLatin1String("minimal")
                || dFast.selectedEffort == QLatin1String("low"));

        // FreeFirst picks free tier and reports >90% estimated savings vs paid/subscription max.
        AutoConfig acFree;
        acFree.profile = AutoProfile::FreeFirst;
        router.setAutoConfig(acFree);
        const RoutingDecision dFree = router.selectDetailed({ QStringLiteral("implement"), 0, {}, {}, {}, {}, Strategy::Auto });
        QVERIFY(dFree.found);
        QCOMPARE(dFree.billingMode, QStringLiteral("free"));
        QVERIFY(dFree.estimatedSavingsPct > 90.0);

        // BudgetGuard reserves stronger model/effort for orchestrator vs implement.
        AutoConfig acBudget;
        acBudget.profile = AutoProfile::BudgetGuard;
        acBudget.allowedModels = { QStringLiteral("oc-free"), QStringLiteral("oc-go"), QStringLiteral("cl-sonnet") };
        router.setAutoConfig(acBudget);
        const RoutingDecision dImpl = router.selectDetailed({ QStringLiteral("implement"), 0, {}, {}, {}, {}, Strategy::Auto });
        const RoutingDecision dOrch = router.selectDetailed({ QStringLiteral("orchestrator"), 0, {}, {}, {}, {}, Strategy::Auto });
        QVERIFY(dImpl.found && dOrch.found);
        QVERIFY(dImpl.effectiveCost < dOrch.effectiveCost);
    }

    void quotaBackpressureFlipsSelection()
    {
        AgentRouter router;
        router.setProfiles(sampleProfiles());
        router.scoringEngine().setCatalog(loadRepoCatalog());

        AutoConfig ac;
        ac.profile = AutoProfile::Value;
        ac.allowedModels = { QStringLiteral("oc-go"), QStringLiteral("cl-haiku") };
        ac.considerEffort = false;
        router.setAutoConfig(ac);

        const RoutingDecision healthy = router.selectDetailed({ QStringLiteral("terminal"), 0, {}, {}, {}, {}, Strategy::Auto });
        QCOMPARE(healthy.selectedProfile, QStringLiteral("cl-haiku"));

        router.setQuotaHeadroom(QStringLiteral("cl-haiku"), 0.05);
        const RoutingDecision drained = router.selectDetailed({ QStringLiteral("terminal"), 0, {}, {}, {}, {}, Strategy::Auto });
        QCOMPARE(drained.selectedProfile, QStringLiteral("oc-go"));
    }

    void bayesianLocalCalibration()
    {
        AgentRouter router;
        router.setProfiles(sampleProfiles());
        router.scoringEngine().setCatalog(loadRepoCatalog());

        AutoConfig ac;
        ac.profile = AutoProfile::Performance;
        ac.allowedModels = { QStringLiteral("oc-go"), QStringLiteral("oc-iceman") };
        ac.considerEffort = false;
        router.setAutoConfig(ac);

        for (int i = 0; i < 25; ++i) {
            router.scoringEngine().recordLocalOutcome(QStringLiteral("oc-go"), QStringLiteral("implement"), false, true, false, 2);
            router.scoringEngine().recordLocalOutcome(QStringLiteral("oc-iceman"), QStringLiteral("implement"), true, true, true, 0);
        }
        const RoutingDecision after = router.selectDetailed({ QStringLiteral("implement"), 0, {}, {}, {}, {}, Strategy::Auto });
        QVERIFY(after.found);
        QCOMPARE(after.selectedProfile, QStringLiteral("oc-iceman"));
        QVERIFY(after.qLocal > 0.85);
        QCOMPARE(after.localSamples, 50);
    }

    void effortFirstEconomicCascade()
    {
        AgentRouter router;
        router.setProfiles(sampleProfiles());
        router.scoringEngine().setCatalog(loadRepoCatalog());

        AutoConfig ac;
        ac.profile = AutoProfile::FreeFirst;
        ac.allowedModels = { QStringLiteral("oc-free"), QStringLiteral("oc-go"), QStringLiteral("cl-sonnet") };
        ac.allowedEfforts = { QStringLiteral("low"), QStringLiteral("medium"), QStringLiteral("max") };
        router.setAutoConfig(ac);

        // Step 1: free@low escalates effort on free tier first (still $0!).
        const RoutingDecision esc1 = router.selectEscalation(QStringLiteral("terminal"), QStringLiteral("oc-free"), {}, 0, QStringLiteral("low"));
        QVERIFY(esc1.found);
        QCOMPARE(esc1.selectedProfile, QStringLiteral("oc-free"));
        QVERIFY(esc1.selectedEffort == QLatin1String("high") || esc1.selectedEffort == QLatin1String("max") || esc1.selectedEffort == QLatin1String("medium"));

        // Step 2: once free is at max, escalates to lowest-cost stronger subscription (oc-go).
        const RoutingDecision esc2 = router.selectEscalation(QStringLiteral("research"), QStringLiteral("oc-free"), {}, 0, QStringLiteral("max"));
        QVERIFY(esc2.found);
        QVERIFY(esc2.selectedProfile == QLatin1String("oc-go") || esc2.selectedProfile == QLatin1String("cl-sonnet"));
    }

    void telemetryStoreWithEffortAndSavings()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString dbPath = tmp.path() + QStringLiteral("/zabot.db");

        zabot::store::StoreWriter writer;
        QVERIFY(writer.open(dbPath, tmp.path() + QStringLiteral("/backups")));

        QVERIFY(writer.execWriteSync([](zabot::store::Database &db, QString *err) {
            return zabot::store::ModelTelemetryStore::recordOutcome(
                       db, QStringLiteral("oc-free"), QStringLiteral("opencode"),
                       QStringLiteral("opencode/deepseek-v4.1-flash-free"), QStringLiteral("implement"),
                       true, true, true, 0, 1200, 0, err, QStringLiteral("medium")) &&
                   zabot::store::ModelTelemetryStore::recordOutcome(
                       db, QStringLiteral("oc-free"), QStringLiteral("opencode"),
                       QStringLiteral("opencode/deepseek-v4.1-flash-free"), QStringLiteral("implement"),
                       false, true, false, 1, 2000, 0, err, QStringLiteral("high"));
        }));

        zabot::store::EventInput d1;
        d1.type = QStringLiteral("router.decision_recorded");
        d1.streamId = QStringLiteral("run:1");
        d1.payload.insert(QStringLiteral("estimated_savings_pct"), 82.0);
        QVERIFY(writer.appendEventSync(std::move(d1)));

        zabot::store::Database ro;
        QVERIFY(ro.open(dbPath, true));
        const auto rows = zabot::store::ModelTelemetryStore::loadOutcomes(ro);
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().successes, 1);
        QCOMPARE(rows.first().failures, 1);
        QCOMPARE(rows.first().lastEffort, QStringLiteral("high"));

        const auto sum = zabot::store::ModelTelemetryStore::summarizeSavings(ro);
        QCOMPARE(sum.decisions, 1);
        QCOMPARE(sum.avgSavingsPct, 82.0);
        writer.close();
    }

    void orchestratorConfigAutoEffortBlock()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString cfgPath = tmp.path() + QStringLiteral("/orchestrator.json");
        QFile f(cfgPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({
            "name": "auto-effort-test",
            "project": ".",
            "agents": {
                "oc-free": { "agent": "opencode", "model": "opencode/deepseek-v4.1-flash-free", "command": "true" },
                "oc-go": {
                    "agent": "opencode-go",
                    "model": "opencode-go/deepseek-v4.1-flash",
                    "command": "true",
                    "billing": { "mode": "subscription", "monthly_cost_usd": 10.0, "relative_weight": 0.2 }
                }
            },
            "roles": {
                "orchestrator": { "agents": ["oc-go", "oc-free"] },
                "implement": { "agents": ["oc-free", "oc-go"] }
            },
            "auto": {
                "enabled": true,
                "profile": "value",
                "consider_effort": true,
                "allowed_efforts": ["low", "medium", "high"],
                "allow_models": ["oc-free", "oc-go"]
            }
        })");
        f.close();

        QStringList errs;
        const auto cfg = zabot::orchestrator::loadOrchestratorConfig(cfgPath, &errs);
        QVERIFY2(cfg.has_value(), qPrintable(errs.join('\n')));
        QVERIFY(cfg->autoConfig.considerEffort);
        QCOMPARE(cfg->autoConfig.allowedEfforts, (QStringList{ QStringLiteral("low"), QStringLiteral("medium"), QStringLiteral("high") }));
    }

    void telemetryV4EffortDecaySeparatesEfforts()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString dbPath = tmp.path() + QStringLiteral("/zabot.db");
        zabot::store::StoreWriter writer;
        QVERIFY(writer.open(dbPath, tmp.path() + QStringLiteral("/backups")));

        const qint64 nowMs = 1800000000000LL;
        const qint64 oldMs = nowMs - 60LL * 86400000LL; // 60 days ago = 2 half-lives -> weight 0.25
        QVERIFY(writer.execWriteSync([&](zabot::store::Database &db, QString *err) {
            return zabot::store::ModelTelemetryStore::recordEffortOutcome(
                       db, QStringLiteral("oc-go"), QStringLiteral("opencode-go"),
                       QStringLiteral("opencode-go/deepseek-v4.1-flash"), QStringLiteral("implement"),
                       QStringLiteral("low"), false, true, false, 1, 5000, 0, err, oldMs) &&
                   zabot::store::ModelTelemetryStore::recordEffortOutcome(
                       db, QStringLiteral("oc-go"), QStringLiteral("opencode-go"),
                       QStringLiteral("opencode-go/deepseek-v4.1-flash"), QStringLiteral("implement"),
                       QStringLiteral("high"), true, true, true, 0, 12000, 0, err, nowMs);
        }));

        zabot::store::Database ro;
        QVERIFY(ro.open(dbPath, true));
        const auto rows = zabot::store::ModelTelemetryStore::loadEffortOutcomes(ro, 30.0, nowMs);
        QCOMPARE(rows.size(), 2);
        bool sawLow = false, sawHigh = false;
        for (const auto &r : rows) {
            if (r.effort == QLatin1String("low")) {
                sawLow = true;
                QVERIFY(qAbs(r.decayWeight - 0.25) < 0.01);
                QVERIFY(qAbs(r.decayedFailures - 0.25) < 0.01);
            } else if (r.effort == QLatin1String("high")) {
                sawHigh = true;
                QVERIFY(qAbs(r.decayWeight - 1.0) < 0.01);
                QCOMPARE(r.successes, 1);
            }
        }
        QVERIFY(sawLow && sawHigh);
        writer.close();
    }

    void quotaFeedCatalogSyncConnectorsAndMissingAlert()
    {
        AgentRouter r;
        r.setProfiles(sampleProfiles());
        const qint64 nowMs = 1800000000000LL;
        const QJsonObject quotaJson{
            { QStringLiteral("windows"), QJsonArray{
                QJsonObject{ { QStringLiteral("provider"), QStringLiteral("opencode-go") },
                             { QStringLiteral("used_5h_pct"), 80.0 },
                             { QStringLiteral("used_weekly_pct"), 30.0 } },
                QJsonObject{ { QStringLiteral("provider"), QStringLiteral("claude-code") },
                             { QStringLiteral("used_5h_pct"), 95.0 },
                             { QStringLiteral("reset_at_ms"), double(nowMs - 1000) } }
            } }
        };
        const auto wins = QuotaFeed::parseJson(quotaJson);
        QCOMPARE(wins.size(), 2);
        QVERIFY(QuotaFeed::applyToRouter(r, wins, nowMs) >= 1);
        QVERIFY(qAbs(r.stats(QStringLiteral("oc-go")).quotaHeadroom - 0.20) < 0.01);

        // CatalogSync connectors (SWE-bench, LiveCodeBench, Terminal-Bench, Aider, BFCL).
        ModelCatalog cat = loadRepoCatalog();
        const QJsonDocument sweDoc(QJsonArray{
            QJsonObject{ { QStringLiteral("model_id"), QStringLiteral("custom-swe-model") },
                         { QStringLiteral("resolved_pct"), 74.5 } }
        });
        QString err;
        QCOMPARE(CatalogSync::mergeConnectorFeed(cat, CatalogSync::Connector::SweBench, sweDoc,
                                                 QStringLiteral("https://example.invalid/swe"), QStringLiteral("2026-12-21"), &err), 1);
        const ModelEntry *m = cat.findById(QStringLiteral("custom-swe-model"));
        QVERIFY(m != nullptr);
        QVERIFY(qAbs(m->benchmarks.value(QStringLiteral("swe_bench_verified")) - 0.745) < 0.001);

        const QJsonDocument lcbDoc(QJsonObject{ { QStringLiteral("custom-lcb"), 68.0 } });
        QCOMPARE(CatalogSync::mergeConnectorFeed(cat, CatalogSync::Connector::LiveCodeBench, lcbDoc, QString(), QString(), &err), 1);

        // Missing model alert (e.g. muse-spark-1.3-contributor absent from local CLI).
        const QStringList missing = CatalogSync::detectMissingModels(
            cat, { QStringLiteral("opencode-go/deepseek-v4.1-flash") }, QStringLiteral("opencode-go/"));
        QVERIFY(missing.size() >= 1);
        QVERIFY(!missing.contains(QStringLiteral("opencode-go/deepseek-v4.1-flash")));

        // TTL cache check.
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString cPath = tmp.path() + QStringLiteral("/cat.json");
        QVERIFY(cat.saveToFile(cPath));
        QVERIFY(CatalogSync::isCacheFresh(cPath, 3600));
    }

    void ed25519CatalogSigningAndTamperDetection()
    {
        if (!CatalogSignature::available())
            QSKIP("Built without libcrypto");
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString privPem = tmp.path() + QStringLiteral("/priv.pem");
        const QString pubPem = tmp.path() + QStringLiteral("/pub.pem");
        const QString catPath = tmp.path() + QStringLiteral("/catalog.json");
        QString err;
        QVERIFY2(CatalogSignature::generateKeypair(privPem, pubPem, &err), qPrintable(err));

        QFile f(catPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({"version":1,"models":[]})");
        f.close();

        QVERIFY2(CatalogSignature::signFile(catPath, privPem, QString(), &err), qPrintable(err));
        QVERIFY2(CatalogSignature::verifyFile(catPath, pubPem, QString(), &err), qPrintable(err));

        // Tampering fails verification.
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(R"({"version":1,"models":[{"id":"evil"}]})");
        f.close();
        QVERIFY(!CatalogSignature::verifyFile(catPath, pubPem, QString(), &err));
    }
};

QTEST_MAIN(AutoRouterTest)
#include "tst_autorouter.moc"
