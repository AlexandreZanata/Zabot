#include <QtTest>

#include "core/orchestrator/OrchestratorConfig.h"
#include "core/router/AgentRouter.h"
#include "core/router/ModelCatalog.h"
#include "core/router/ModelScoringEngine.h"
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
        auto mk = [](const QString &id, const QString &agent, const QString &model) {
            ProfileEntry e;
            e.profile.id = id;
            e.profile.agent = agent;
            e.profile.model = model;
            e.profile.command = QStringLiteral("true");
            return e;
        };
        return {
            mk(QStringLiteral("oc-free"), QStringLiteral("opencode"), QStringLiteral("opencode/deepseek-v4.1-flash-free")),
            mk(QStringLiteral("oc-go"), QStringLiteral("opencode-go"), QStringLiteral("opencode-go/deepseek-v4.1-flash")),
            mk(QStringLiteral("cl-haiku"), QStringLiteral("claude-code"), QStringLiteral("haiku")),
            mk(QStringLiteral("cl-sonnet"), QStringLiteral("claude-code"), QStringLiteral("sonnet")),
            mk(QStringLiteral("cl-opus"), QStringLiteral("claude-code"), QStringLiteral("opus")),
            mk(QStringLiteral("codex"), QStringLiteral("codex"), QStringLiteral("gpt-5-codex")),
        };
    }

private slots:
    void catalogLoadResolveAndMerge()
    {
        ModelCatalog cat = loadRepoCatalog();
        QVERIFY(cat.models().size() >= 8);

        const ModelEntry *freeM = cat.resolve(QStringLiteral("opencode"), QStringLiteral("opencode/deepseek-v4.1-flash-free"));
        const ModelEntry *goM = cat.resolve(QStringLiteral("opencode-go"), QStringLiteral("opencode-go/deepseek-v4.1-flash"));
        QVERIFY(freeM && goM);
        QCOMPARE(freeM->id, QStringLiteral("deepseek-v4.1-flash-free"));
        QCOMPARE(goM->id, QStringLiteral("deepseek-v4.1-flash-go"));
        QCOMPARE(freeM->billing.mode, QStringLiteral("free"));
        QCOMPARE(goM->billing.mode, QStringLiteral("subscription"));

        // Merge Artificial Analysis v2 response (must keep attribution and preserve free mode).
        const QByteArray aaPayload = R"({
            "data": [
                {
                    "slug": "deepseek-v4.1-flash-free",
                    "name": "DeepSeek V4.1 Flash",
                    "model_creator": { "slug": "deepseek", "name": "DeepSeek" },
                    "evaluations": {
                        "artificial_analysis_intelligence_index": 71.0,
                        "artificial_analysis_coding_index": 74.0
                    },
                    "pricing": {
                        "price_1m_input_tokens": 0.2,
                        "price_1m_output_tokens": 0.8
                    },
                    "median_output_tokens_per_second": 130.0,
                    "median_time_to_first_token_seconds": 0.5
                }
            ]
        })";
        QString err;
        QCOMPARE(cat.mergeArtificialAnalysisV2(QJsonDocument::fromJson(aaPayload),
                                               QStringLiteral("http://mock/models"),
                                               QStringLiteral("2026-12-20"), &err), 1);
        const ModelEntry *updated = cat.findById(QStringLiteral("deepseek-v4.1-flash-free"));
        QVERIFY(updated);
        QVERIFY(std::abs(updated->benchmarks.value(QStringLiteral("aa_intelligence")) - 0.71) < 1e-6);
        QCOMPARE(updated->billing.mode, QStringLiteral("free")); // preserved!
        QCOMPARE(updated->speed.outputTps, 130.0);
        QCOMPARE(updated->speed.ttftMs, 500.0);
        QVERIFY(cat.allAttributions().join('\n').contains(QStringLiteral("Artificial Analysis")));

        // Merge external snapshot (SWE-bench / Terminal-Bench).
        const QJsonObject ext = QJsonDocument::fromJson(R"({
            "models": {
                "claude-sonnet": { "swe_bench_verified": 88.5, "terminal_bench": 0.84 }
            }
        })").object();
        QCOMPARE(cat.mergeExternalBenchmarks(ext, QStringLiteral("ext-1"), QStringLiteral("Ext"), QStringLiteral("Ext Attr")), 1);
        const ModelEntry *sonnet = cat.findById(QStringLiteral("claude-sonnet"));
        QVERIFY(sonnet);
        QVERIFY(std::abs(sonnet->benchmarks.value(QStringLiteral("swe_bench_verified")) - 0.885) < 1e-6);
    }

    void scoringProfilesAndAllowlist()
    {
        AgentRouter router;
        router.setProfiles(sampleProfiles());
        router.scoringEngine().setCatalog(loadRepoCatalog());

        // FreeFirst picks free model and reports savings vs costliest.
        AutoConfig acFree;
        acFree.profile = AutoProfile::FreeFirst;
        router.setAutoConfig(acFree);
        const RoutingDecision dFree = router.selectDetailed({ QStringLiteral("implement"), 0, {}, {}, {}, {}, Strategy::Auto });
        QVERIFY(dFree.found);
        QCOMPARE(dFree.selectedProfile, QStringLiteral("oc-free"));
        QVERIFY(dFree.estimatedSavingsPct > 90.0);

        // Performance picks top model (opus or sonnet).
        AutoConfig acPerf;
        acPerf.profile = AutoProfile::Performance;
        router.setAutoConfig(acPerf);
        const RoutingDecision dPerf = router.selectDetailed({ QStringLiteral("implement"), 0, {}, {}, {}, {}, Strategy::Auto });
        QVERIFY(dPerf.found);
        QVERIFY(dPerf.selectedProfile == QLatin1String("cl-opus") || dPerf.selectedProfile == QLatin1String("cl-sonnet"));

        // Allowlist strictly filters out Opus and Sonnet.
        acPerf.allowedModels = { QStringLiteral("oc-free"), QStringLiteral("oc-go"), QStringLiteral("cl-haiku") };
        router.setAutoConfig(acPerf);
        const RoutingDecision dAllowed = router.selectDetailed({ QStringLiteral("implement"), 0, {}, {}, {}, {}, Strategy::Auto });
        QVERIFY(dAllowed.found);
        QCOMPARE(dAllowed.selectedProfile, QStringLiteral("cl-haiku"));
        QCOMPARE(dAllowed.ranking.size(), 3);

        // BudgetGuard reserves stronger model for orchestrator/review and cheap/free for implement.
        AutoConfig acBudget;
        acBudget.profile = AutoProfile::BudgetGuard;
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
        router.setAutoConfig(ac);

        const RoutingDecision healthy = router.selectDetailed({ QStringLiteral("implement"), 0, {}, {}, {}, {}, Strategy::Auto });
        QCOMPARE(healthy.selectedProfile, QStringLiteral("oc-go"));

        // Drain oc-go quota headroom to 6%: dynamic backpressure raises effective cost and flips to cl-haiku.
        router.setQuotaHeadroom(QStringLiteral("oc-go"), 0.06);
        const RoutingDecision drained = router.selectDetailed({ QStringLiteral("implement"), 0, {}, {}, {}, {}, Strategy::Auto });
        QCOMPARE(drained.selectedProfile, QStringLiteral("cl-haiku"));
    }

    void bayesianLocalCalibration()
    {
        AgentRouter router;
        router.setProfiles(sampleProfiles());
        router.scoringEngine().setCatalog(loadRepoCatalog());

        AutoConfig ac;
        ac.profile = AutoProfile::Performance;
        ac.allowedModels = { QStringLiteral("cl-sonnet"), QStringLiteral("codex") };
        router.setAutoConfig(ac);

        const RoutingDecision before = router.selectDetailed({ QStringLiteral("implement"), 0, {}, {}, {}, {}, Strategy::Auto });
        QVERIFY(before.found);

        // Simulate 25 failed local verify attempts on cl-sonnet and 25 clean passes on codex.
        for (int i = 0; i < 25; ++i) {
            router.scoringEngine().recordLocalOutcome(QStringLiteral("cl-sonnet"), QStringLiteral("implement"), false, true, false, 2);
            router.scoringEngine().recordLocalOutcome(QStringLiteral("codex"), QStringLiteral("implement"), true, true, true, 0);
        }
        const RoutingDecision after = router.selectDetailed({ QStringLiteral("implement"), 0, {}, {}, {}, {}, Strategy::Auto });
        QVERIFY(after.found);
        QCOMPARE(after.selectedProfile, QStringLiteral("codex"));
        QVERIFY(after.qLocal > 0.85);
        QCOMPARE(after.localSamples, 50);
    }

    void economicCascadeEscalation()
    {
        AgentRouter router;
        router.setProfiles(sampleProfiles());
        router.scoringEngine().setCatalog(loadRepoCatalog());

        AutoConfig ac;
        ac.profile = AutoProfile::FreeFirst;
        ac.allowedModels = { QStringLiteral("oc-free"), QStringLiteral("oc-go"), QStringLiteral("cl-sonnet"), QStringLiteral("cl-opus") };
        router.setAutoConfig(ac);

        const RoutingDecision esc1 = router.selectEscalation(QStringLiteral("implement"), QStringLiteral("oc-free"));
        QVERIFY(esc1.found);
        QCOMPARE(esc1.selectedProfile, QStringLiteral("oc-go")); // climbs economically, not straight to opus!

        const RoutingDecision esc2 = router.selectEscalation(QStringLiteral("implement"), QStringLiteral("oc-go"));
        QVERIFY(esc2.found);
        QCOMPARE(esc2.selectedProfile, QStringLiteral("cl-sonnet"));
    }

    void telemetryStoreAndSavings()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString dbPath = tmp.path() + QStringLiteral("/zabot.db");

        zabot::store::StoreWriter writer;
        QVERIFY(writer.open(dbPath, tmp.path() + QStringLiteral("/backups")));

        QVERIFY(writer.execWriteSync([](zabot::store::Database &db, QString *err) {
            return zabot::store::ModelTelemetryStore::recordOutcome(
                       db, QStringLiteral("oc-free"), QStringLiteral("opencode"),
                       QStringLiteral("deepseek-v4.1-flash-free"), QStringLiteral("implement"),
                       true, true, true, 0, 1200, 0, err) &&
                   zabot::store::ModelTelemetryStore::recordOutcome(
                       db, QStringLiteral("oc-free"), QStringLiteral("opencode"),
                       QStringLiteral("deepseek-v4.1-flash-free"), QStringLiteral("implement"),
                       false, true, false, 1, 2000, 0, err);
        }));

        zabot::store::EventInput d1;
        d1.type = QStringLiteral("router.decision_recorded");
        d1.streamId = QStringLiteral("run:1");
        d1.payload.insert(QStringLiteral("estimated_savings_pct"), 80.0);
        QVERIFY(writer.appendEventSync(std::move(d1)));

        zabot::store::EventInput esc;
        esc.type = QStringLiteral("router.escalated");
        esc.streamId = QStringLiteral("run:1");
        QVERIFY(writer.appendEventSync(std::move(esc)));

        zabot::store::Database ro;
        QVERIFY(ro.open(dbPath, true));
        const auto rows = zabot::store::ModelTelemetryStore::loadOutcomes(ro);
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().successes, 1);
        QCOMPARE(rows.first().failures, 1);
        QCOMPARE(rows.first().verifyPass, 1);
        QCOMPARE(rows.first().verifyFail, 1);
        QCOMPARE(rows.first().repairTurns, 1);

        const auto sum = zabot::store::ModelTelemetryStore::summarizeSavings(ro);
        QCOMPARE(sum.decisions, 1);
        QCOMPARE(sum.escalations, 1);
        QCOMPARE(sum.avgSavingsPct, 80.0);
        writer.close();
    }

    void orchestratorConfigAutoBlock()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString cfgPath = tmp.path() + QStringLiteral("/orchestrator.json");
        QFile f(cfgPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({
            "name": "auto-test",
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
                "allow_models": ["oc-free", "oc-go"]
            }
        })");
        f.close();

        QStringList errs;
        const auto cfg = zabot::orchestrator::loadOrchestratorConfig(cfgPath, &errs);
        QVERIFY2(cfg.has_value(), qPrintable(errs.join('\n')));
        QVERIFY(cfg->autoEnabled);
        QCOMPARE(cfg->autoConfig.profile, AutoProfile::Value);
        QVERIFY(cfg->autoConfig.cascade);
        QCOMPARE(cfg->autoConfig.allowedModels.size(), 2);
        QCOMPARE(cfg->roleStrategy.value(QStringLiteral("implement")), Strategy::Auto);
        QCOMPARE(cfg->billingOverrides.value(QStringLiteral("oc-go")).relativeWeight, 0.2);
    }
};

QTEST_MAIN(AutoRouterTest)
#include "tst_autorouter.moc"
