#include "CatalogCommands.h"

#include "core/goals/RunStore.h"
#include "core/i18n/Translator.h"
#include "core/orchestrator/OrchestratorConfig.h"
#include "core/router/AgentRouter.h"
#include "core/router/ModelCatalog.h"
#include "core/router/ModelScoringEngine.h"
#include "core/secrets/SecretVault.h"
#include "core/store/Database.h"
#include "core/store/ModelTelemetryStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTextStream>

namespace zabot::ctl {

namespace {

QTextStream &out()
{
    static QTextStream s(stdout);
    return s;
}

QTextStream &err()
{
    static QTextStream s(stderr);
    return s;
}

QString takeOpt(QStringList &args, const QString &name)
{
    const int i = args.indexOf(name);
    if (i < 0 || i + 1 >= args.size())
        return QString();
    const QString v = args.at(i + 1);
    args.removeAt(i + 1);
    args.removeAt(i);
    return v;
}

QStringList takeAllOpts(QStringList &args, const QString &name)
{
    QStringList vals;
    while (true) {
        const QString v = takeOpt(args, name);
        if (v.isEmpty())
            break;
        vals << v;
    }
    return vals;
}

bool takeFlag(QStringList &args, const QString &name)
{
    return args.removeAll(name) > 0;
}

router::ModelCatalog loadEffectiveCatalog(const QString &explicitPath, QString *usedPath = nullptr)
{
    router::ModelCatalog cat;
    const QString userPath = router::ModelCatalog::defaultUserCatalogPath();
    const QString bundledPath = router::ModelCatalog::bundledCatalogPath();

    QString chosen;
    if (!explicitPath.isEmpty())
        chosen = explicitPath;
    else if (!userPath.isEmpty() && QFileInfo::exists(userPath))
        chosen = userPath;
    else
        chosen = bundledPath;

    if (!chosen.isEmpty() && QFileInfo::exists(chosen)) {
        cat.loadFromFile(chosen);
        if (usedPath) *usedPath = chosen;
    }
    return cat;
}

bool fetchUrlWithCurl(const QString &url, const QString &apiKeyHeader, QByteArray *body, QString *error)
{
    const QString curl = QStandardPaths::findExecutable(QStringLiteral("curl"));
    if (curl.isEmpty()) {
        if (error) *error = i18n::tr("catalog.curl_missing");
        return false;
    }
    QStringList cargs{ QStringLiteral("-fsSL"), QStringLiteral("--max-time"), QStringLiteral("30") };
    if (!apiKeyHeader.isEmpty())
        cargs << QStringLiteral("-H") << apiKeyHeader;
    cargs << url;

    QProcess p;
    p.start(curl, cargs);
    if (!p.waitForFinished(35000)) {
        p.kill();
        if (error) *error = i18n::tr("catalog.fetch_fail", { url, QStringLiteral("timeout") });
        return false;
    }
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        const QString msg = secrets::Redactor::instance().redact(QString::fromUtf8(p.readAllStandardError()).trimmed());
        if (error) *error = i18n::tr("catalog.fetch_fail", { url, msg });
        return false;
    }
    if (body) *body = p.readAllStandardOutput();
    return true;
}

void hydrateLocalTelemetry(router::ModelScoringEngine &engine)
{
    QString dErr;
    const QString d = goals::dataRoot(&dErr);
    if (d.isEmpty())
        return;
    const QString dbPath = d + QStringLiteral("/zabot.db");
    if (!QFileInfo::exists(dbPath))
        return;
    store::Database ro;
    if (!ro.open(dbPath, true))
        return;
    const auto outcomes = store::ModelTelemetryStore::loadOutcomes(ro);
    for (const auto &o : outcomes) {
        router::LocalModelStats st;
        st.turnsOk = o.successes;
        st.turnsFailed = o.failures;
        st.verifyPass = o.verifyPass;
        st.verifyFail = o.verifyFail;
        st.repairTurns = o.repairTurns;
        st.totalDurationMs = o.totalDurationMs;
        st.totalCostMicros = o.totalCostMicros;
        engine.setLocalStats(o.profileId, o.role, st);
    }
}

} // namespace

int runCatalogCommand(QStringList args)
{
    if (args.isEmpty()) {
        err() << i18n::tr("cli.usage_hint") << "\n";
        return 1;
    }
    const QString sub = args.takeFirst();
    const bool json = takeFlag(args, QStringLiteral("--json"));
    const QString catalogOpt = takeOpt(args, QStringLiteral("--catalog"));

    if (sub == QLatin1String("list")) {
        QString used;
        const router::ModelCatalog cat = loadEffectiveCatalog(catalogOpt, &used);
        if (cat.models().isEmpty()) {
            err() << i18n::tr("catalog.not_found", { catalogOpt.isEmpty() ? QStringLiteral("model-catalog.json") : catalogOpt }) << "\n";
            return 1;
        }
        if (json) {
            out() << QJsonDocument(cat.toJson()).toJson(QJsonDocument::Indented);
        } else {
            for (const auto &m : cat.models()) {
                out() << m.id << "\t" << m.provider << "\t" << m.billing.mode
                      << "\taa_int=" << QString::number(m.benchmarks.value(QStringLiteral("aa_intelligence"), 0.0), 'f', 2)
                      << "\tswe=" << QString::number(m.benchmarks.value(QStringLiteral("swe_bench_verified"), 0.0), 'f', 2)
                      << "\ttps=" << QString::number(m.speed.outputTps, 'f', 0) << "\n";
            }
            for (const QString &attr : cat.allAttributions())
                out() << "# " << attr << "\n";
        }
        return 0;
    }

    if (sub == QLatin1String("show") && !args.isEmpty()) {
        const router::ModelCatalog cat = loadEffectiveCatalog(catalogOpt);
        const router::ModelEntry *m = cat.resolve(QString(), args.first());
        if (!m) {
            err() << i18n::tr("catalog.model_not_found", { args.first() }) << "\n";
            return 1;
        }
        QJsonObject o = m->toJson();
        o.insert(QStringLiteral("attributions"), QJsonArray::fromStringList(cat.attributionsFor(m->sourceIds)));
        out() << QJsonDocument(o).toJson(QJsonDocument::Indented);
        return 0;
    }

    if (sub == QLatin1String("sync")) {
        const QString aaUrl = takeOpt(args, QStringLiteral("--aa-url"));
        const QString aaKeyEnv = takeOpt(args, QStringLiteral("--aa-api-key-env"));
        const QString outPathOpt = takeOpt(args, QStringLiteral("--out"));
        const QStringList mergeFiles = takeAllOpts(args, QStringLiteral("--merge-json"));
        const bool skipAa = takeFlag(args, QStringLiteral("--no-aa"));

        router::ModelCatalog cat = loadEffectiveCatalog(catalogOpt);
        const QString effectiveKeyEnv = aaKeyEnv.isEmpty() ? QStringLiteral("ARTIFICIAL_ANALYSIS_API_KEY") : aaKeyEnv;
        const bool explicitAaUrl = !aaUrl.isEmpty();

        if (!skipAa && (explicitAaUrl || !qEnvironmentVariable(effectiveKeyEnv.toUtf8().constData()).isEmpty())) {
            QString apiKey = qEnvironmentVariable(effectiveKeyEnv.toUtf8().constData());
            if (apiKey.isEmpty() && !explicitAaUrl) {
                QString dErr;
                const QString d = goals::dataRoot(&dErr);
                if (!d.isEmpty()) {
                    secrets::SecretVault vault(d);
                    if (const auto stored = vault.get(QStringLiteral("artificial_analysis_api_key")))
                        apiKey = *stored;
                }
            }
            if (!apiKey.isEmpty())
                secrets::Redactor::instance().registerSecret(apiKey);

            const QString targetUrl = explicitAaUrl ? aaUrl : QStringLiteral("https://artificialanalysis.ai/api/v2/language/models");
            if (apiKey.isEmpty() && !explicitAaUrl) {
                err() << i18n::tr("catalog.aa_key_missing", { effectiveKeyEnv }) << "\n";
                return 1;
            }
            QByteArray raw;
            QString fetchErr;
            const QString header = apiKey.isEmpty() ? QString() : QStringLiteral("x-api-key: %1").arg(apiKey);
            if (!fetchUrlWithCurl(targetUrl, header, &raw, &fetchErr)) {
                err() << fetchErr << "\n";
                return 1;
            }
            QJsonParseError pe {};
            const QJsonDocument doc = QJsonDocument::fromJson(raw, &pe);
            if (pe.error != QJsonParseError::NoError) {
                err() << pe.errorString() << "\n";
                return 1;
            }
            QString mergeErr;
            if (cat.mergeArtificialAnalysisV2(doc, targetUrl, QString(), &mergeErr) < 0) {
                err() << mergeErr << "\n";
                return 1;
            }
        }

        for (const QString &file : mergeFiles) {
            QFile f(file);
            if (!f.open(QIODevice::ReadOnly)) {
                err() << f.errorString() << "\n";
                return 1;
            }
            QJsonParseError pe {};
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
            if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
                err() << pe.errorString() << "\n";
                return 1;
            }
            QString mergeErr;
            const QString base = QFileInfo(file).completeBaseName();
            if (cat.mergeExternalBenchmarks(doc.object(), base, base, QStringLiteral("External snapshot: %1").arg(base), &mergeErr) < 0) {
                err() << mergeErr << "\n";
                return 1;
            }
        }

        const QString destPath = outPathOpt.isEmpty() ? router::ModelCatalog::defaultUserCatalogPath() : outPathOpt;
        QString saveErr;
        if (!cat.saveToFile(destPath, &saveErr)) {
            err() << saveErr << "\n";
            return 1;
        }
        out() << i18n::tr("catalog.synced", { destPath, QString::number(cat.models().size()), QString::number(cat.sources().size()) }) << "\n";
        for (const QString &attr : cat.allAttributions())
            out() << "# " << attr << "\n";
        return 0;
    }

    err() << i18n::tr("cli.usage_hint") << "\n";
    return 1;
}

int runAutoCommand(QStringList args)
{
    if (args.isEmpty()) {
        err() << i18n::tr("cli.usage_hint") << "\n";
        return 1;
    }
    const QString sub = args.takeFirst();
    const bool json = takeFlag(args, QStringLiteral("--json"));
    const QString cfgPath = takeOpt(args, QStringLiteral("--config"));
    const QString roleOpt = takeOpt(args, QStringLiteral("--role"));
    const QString profileOpt = takeOpt(args, QStringLiteral("--profile"));
    const QString allowOpt = takeOpt(args, QStringLiteral("--allow"));
    const QString effortsOpt = takeOpt(args, QStringLiteral("--effort"));
    const QString catalogOpt = takeOpt(args, QStringLiteral("--catalog"));

    if (cfgPath.isEmpty()) {
        err() << i18n::tr("cli.usage_hint") << "\n";
        return 1;
    }

    QStringList errs;
    auto cfg = orchestrator::loadOrchestratorConfig(cfgPath, &errs);
    if (!cfg) {
        for (const QString &e : errs)
            err() << "  - " << e << "\n";
        return 1;
    }

    router::AgentRouter router;
    router.setProfiles(cfg->profiles);
    for (auto it = cfg->roleOrder.constBegin(); it != cfg->roleOrder.constEnd(); ++it)
        router.setRoleOrder(it.key(), it.value(), router::Strategy::Auto);

    router::AutoConfig ac = cfg->autoConfig;
    if (!profileOpt.isEmpty())
        ac.profile = router::parseAutoProfile(profileOpt, ac.profile);
    if (!allowOpt.isEmpty())
        ac.allowedModels = allowOpt.split(QLatin1Char(','), Qt::SkipEmptyParts);
    if (!effortsOpt.isEmpty()) {
        if (effortsOpt.trimmed().toLower() == QLatin1String("auto"))
            ac.considerEffort = true;
        else
            ac.allowedEfforts = effortsOpt.split(QLatin1Char(','), Qt::SkipEmptyParts);
    }
    router.setAutoConfig(ac);
    for (auto bit = cfg->billingOverrides.constBegin(); bit != cfg->billingOverrides.constEnd(); ++bit)
        router.scoringEngine().setBillingOverride(bit.key(), bit.value());
    router.scoringEngine().setCatalog(loadEffectiveCatalog(catalogOpt.isEmpty() ? cfg->autoCatalogPath : catalogOpt));
    hydrateLocalTelemetry(router.scoringEngine());

    if (sub == QLatin1String("recommend")) {
        const QString role = roleOpt.isEmpty() ? QStringLiteral("implement") : roleOpt;
        router::SelectionRequest req;
        req.role = role;
        req.strategy = router::Strategy::Auto;
        const router::RoutingDecision dec = router.selectDetailed(req);
        if (json) {
            out() << QJsonDocument(dec.toJson()).toJson(QJsonDocument::Indented);
        } else {
            out() << dec.reason << "\n";
            for (const auto &r : dec.ranking) {
                out() << "  - " << r.profileId << "@" << r.effort << " (" << r.billingMode << ")"
                      << " score=" << QString::number(r.score, 'f', 3)
                      << " Q_eff=" << QString::number(r.qEff, 'f', 2)
                      << " (prior=" << QString::number(r.qPrior, 'f', 2)
                      << ", local=" << QString::number(r.qLocal, 'f', 2)
                      << ", n=" << r.localSamples << ")"
                      << " cost_eff=" << QString::number(r.effectiveCost, 'f', 2)
                      << " (x" << QString::number(r.costMultiplier, 'f', 2) << ")"
                      << " t=" << QString::number(r.effectiveTimeS, 'f', 1) << "s\n";
            }
            for (const QString &attr : dec.attributions)
                out() << "# " << attr << "\n";
        }
        return dec.found ? 0 : 1;
    }

    if (sub == QLatin1String("plan")) {
        const QStringList roles{ QStringLiteral("orchestrator"), QStringLiteral("implement"),
                                 QStringLiteral("test"), QStringLiteral("repair"), QStringLiteral("review") };
        QJsonObject planObj;
        planObj.insert(QStringLiteral("auto_profile"), router::autoProfileName(ac.profile));
        QJsonObject rolesObj;
        QString implementProvider;
        for (const QString &role : roles) {
            router::SelectionRequest req;
            req.role = role;
            req.strategy = router::Strategy::Auto;
            if (role == QLatin1String("review") && !implementProvider.isEmpty())
                req.excludeProviders.insert(implementProvider);
            router::RoutingDecision dec = router.selectDetailed(req);
            if (!dec.found && !req.excludeProviders.isEmpty()) {
                req.excludeProviders.clear();
                dec = router.selectDetailed(req);
            }
            if (role == QLatin1String("implement") && dec.found)
                implementProvider = dec.selectedAgent;
            rolesObj.insert(role, dec.toJson());
            if (!json) {
                out() << role << " -> " << (dec.found ? (dec.selectedProfile + QLatin1Char('@') + dec.selectedEffort) : QStringLiteral("NONE"))
                      << " | " << dec.reason << "\n";
            }
        }
        planObj.insert(QStringLiteral("roles"), rolesObj);
        if (json)
            out() << QJsonDocument(planObj).toJson(QJsonDocument::Indented);
        return 0;
    }

    err() << i18n::tr("cli.usage_hint") << "\n";
    return 1;
}

} // namespace zabot::ctl
