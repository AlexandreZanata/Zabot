#include "CatalogCommands.h"

#include "core/goals/RunStore.h"
#include "core/goals/Sandbox.h"
#include "core/i18n/Translator.h"
#include "core/orchestrator/OrchestratorConfig.h"
#include "core/router/AgentRouter.h"
#include "core/router/CatalogSignature.h"
#include "core/router/CatalogSync.h"
#include "core/router/ModelCatalog.h"
#include "core/router/ModelScoringEngine.h"
#include "core/router/QuotaFeed.h"
#include "core/secrets/SecretVault.h"
#include "core/store/Database.h"
#include "core/store/ModelTelemetryStore.h"
#include "core/store/StoreWriter.h"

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

void hydrateLocalTelemetry(router::ModelScoringEngine &engine, double halfLifeDays = 30.0)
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
    const auto effOutcomes = store::ModelTelemetryStore::loadEffortOutcomes(ro, halfLifeDays);
    for (const auto &o : effOutcomes) {
        router::LocalModelStats st;
        st.turnsOk = o.successes;
        st.turnsFailed = o.failures;
        st.verifyPass = o.verifyPass;
        st.verifyFail = o.verifyFail;
        st.repairTurns = o.repairTurns;
        st.totalDurationMs = o.totalDurationMs;
        st.totalCostMicros = o.totalCostMicros;
        st.effTurnsOk = o.decayedSuccesses;
        st.effTurnsFailed = o.decayedFailures;
        st.effVerifyPass = o.decayedVerifyPass;
        st.effVerifyFail = o.decayedVerifyFail;
        st.effRepairTurns = o.decayedRepairTurns;
        engine.setLocalEffortStats(o.profileId, o.role, o.effort, st);
    }
}

void hydrateQuotas(router::AgentRouter &router)
{
    QString dErr;
    const QString d = goals::dataRoot(&dErr);
    if (d.isEmpty())
        return;
    const QString qp = router::QuotaFeed::defaultPath(d);
    if (QFileInfo::exists(qp))
        router::QuotaFeed::applyToRouter(router, router::QuotaFeed::loadFromFile(qp));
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

    if (sub == QLatin1String("keygen")) {
        const QString privOut = takeOpt(args, QStringLiteral("--priv"));
        const QString pubOut = takeOpt(args, QStringLiteral("--pub"));
        if (privOut.isEmpty() || pubOut.isEmpty()) {
            err() << i18n::tr("cli.usage_hint") << "\n";
            return 1;
        }
        QString kErr;
        if (!router::CatalogSignature::generateKeypair(privOut, pubOut, &kErr)) {
            err() << kErr << "\n";
            return 1;
        }
        out() << i18n::tr("catalog.key_generated", { privOut, pubOut }) << "\n";
        return 0;
    }

    if (sub == QLatin1String("sign") && !args.isEmpty()) {
        const QString keyPath = takeOpt(args, QStringLiteral("--key"));
        const QString sigOut = takeOpt(args, QStringLiteral("--out"));
        const QString catPath = args.first();
        if (keyPath.isEmpty()) {
            err() << i18n::tr("cli.usage_hint") << "\n";
            return 1;
        }
        QString sErr;
        if (!router::CatalogSignature::signFile(catPath, keyPath, sigOut, &sErr)) {
            err() << sErr << "\n";
            return 1;
        }
        const QString finalSig = sigOut.isEmpty() ? router::CatalogSignature::defaultSigPath(catPath) : sigOut;
        out() << i18n::tr("catalog.signed_ok", { finalSig }) << "\n";
        return 0;
    }

    if (sub == QLatin1String("verify") && !args.isEmpty()) {
        const QString pubPath = takeOpt(args, QStringLiteral("--pubkey"));
        const QString sigIn = takeOpt(args, QStringLiteral("--sig"));
        const QString catPath = args.first();
        if (pubPath.isEmpty()) {
            err() << i18n::tr("cli.usage_hint") << "\n";
            return 1;
        }
        QString vErr;
        if (!router::CatalogSignature::verifyFile(catPath, pubPath, sigIn, &vErr)) {
            err() << vErr << "\n";
            return 1;
        }
        out() << i18n::tr("catalog.verify_ok", { catPath }) << "\n";
        return 0;
    }

    if (sub == QLatin1String("check-missing")) {
        const QString cmdOpt = takeOpt(args, QStringLiteral("--cmd"));
        const QString prefixOpt = takeOpt(args, QStringLiteral("--prefix"));
        const QString modelsFile = takeOpt(args, QStringLiteral("--models-file"));
        QStringList avail;
        if (!modelsFile.isEmpty()) {
            QFile f(modelsFile);
            if (!f.open(QIODevice::ReadOnly)) { err() << f.errorString() << "\n"; return 1; }
            avail = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        } else {
            const QString bin = cmdOpt.isEmpty() ? QStringLiteral("opencode") : cmdOpt;
            QProcess p;
            p.start(bin, { QStringLiteral("models") });
            if (!p.waitForFinished(15000) || p.exitCode() != 0) {
                err() << QString::fromUtf8(p.readAllStandardError()).trimmed() << "\n";
                return 1;
            }
            avail = QString::fromUtf8(p.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        }
        const router::ModelCatalog cat = loadEffectiveCatalog(catalogOpt);
        const QStringList missing = router::CatalogSync::detectMissingModels(cat, avail, prefixOpt);
        if (json) {
            out() << QJsonDocument(QJsonObject{ { QStringLiteral("missing"), QJsonArray::fromStringList(missing) } })
                         .toJson(QJsonDocument::Indented);
        } else if (!missing.isEmpty()) {
            err() << i18n::tr("catalog.missing_alert", { missing.join(QStringLiteral(", ")) }) << "\n";
        }
        return missing.isEmpty() ? 0 : 3;
    }

    if (sub == QLatin1String("sync")) {
        const QString aaUrl = takeOpt(args, QStringLiteral("--aa-url"));
        const QString aaKeyEnv = takeOpt(args, QStringLiteral("--aa-api-key-env"));
        const QString outPathOpt = takeOpt(args, QStringLiteral("--out"));
        const QStringList mergeFiles = takeAllOpts(args, QStringLiteral("--merge-json"));
        const QString connectorOpt = takeOpt(args, QStringLiteral("--connector"));
        const QString ttlHoursStr = takeOpt(args, QStringLiteral("--ttl-hours"));
        const QString pubkeyOpt = takeOpt(args, QStringLiteral("--pubkey"));
        const bool requireSigned = takeFlag(args, QStringLiteral("--require-signed"));
        const bool skipAa = takeFlag(args, QStringLiteral("--no-aa"));

        const QString destPath = outPathOpt.isEmpty() ? router::ModelCatalog::defaultUserCatalogPath() : outPathOpt;
        const qint64 ttlHours = ttlHoursStr.toLongLong();
        if (ttlHours > 0 && router::CatalogSync::isCacheFresh(destPath, ttlHours * 3600)) {
            out() << i18n::tr("catalog.cache_fresh", { destPath }) << "\n";
            return 0;
        }
        if (requireSigned) {
            const QString srcPath = catalogOpt.isEmpty() ? router::ModelCatalog::bundledCatalogPath() : catalogOpt;
            QString vErr;
            if (pubkeyOpt.isEmpty() || !router::CatalogSignature::verifyFile(srcPath, pubkeyOpt, QString(), &vErr)) {
                err() << (vErr.isEmpty() ? i18n::tr("catalog.verify_fail", { srcPath }) : vErr) << "\n";
                return 1;
            }
        }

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

        const auto conn = router::CatalogSync::parseConnector(connectorOpt);
        for (const QString &file : mergeFiles) {
            QFile f(file);
            if (!f.open(QIODevice::ReadOnly)) {
                err() << f.errorString() << "\n";
                return 1;
            }
            QJsonParseError pe {};
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
            if (pe.error != QJsonParseError::NoError) {
                err() << pe.errorString() << "\n";
                return 1;
            }
            QString mergeErr;
            if (router::CatalogSync::mergeConnectorFeed(cat, conn, doc, file, QString(), &mergeErr) < 0) {
                err() << mergeErr << "\n";
                return 1;
            }
        }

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

    if (sub == QLatin1String("probe-efforts")) {
        const QString cmdOpt = takeOpt(args, QStringLiteral("--cmd"));
        const QString outPathOpt = takeOpt(args, QStringLiteral("--out"));
        const QString filterOpt = takeOpt(args, QStringLiteral("--models"));
        const QString programBase = cmdOpt.isEmpty() ? QStringLiteral("opencode") : cmdOpt;
        const QStringList baseArgs = { QStringLiteral("acp") };
        const QStringList filters = filterOpt.isEmpty() ? QStringList() : filterOpt.split(QLatin1Char(','), Qt::SkipEmptyParts);

        router::ModelCatalog cat = loadEffectiveCatalog(catalogOpt);
        const QString destPath = outPathOpt.isEmpty() ? router::ModelCatalog::defaultUserCatalogPath() : outPathOpt;
        const QString probeCwd = QDir::tempPath();
        const QProcessEnvironment sysEnv = QProcessEnvironment::systemEnvironment();

        // Start a single sandboxed ACP session and query configOptions for each matching model.
        QString prog = programBase;
        QStringList runArgs = baseArgs;
        goals::SandboxPolicy sp;
        sp.enabled = goals::sandbox::available();
        sp.hideHome = true;
        sp.network = true;
        sp.writable = goals::sandbox::agentWritable(QStringLiteral("opencode"));
        sp.readable = goals::sandbox::agentReadable(QStringLiteral("opencode"));
        sp.masked = goals::sandbox::agentMasked(QStringLiteral("opencode"));
        sp.cwd = probeCwd;
        if (sp.enabled)
            goals::sandbox::wrap(sp, sysEnv, &prog, &runArgs);

        QProcess proc;
        proc.setWorkingDirectory(probeCwd);
        proc.setProcessEnvironment(sysEnv);
        proc.start(prog, runArgs);
        if (!proc.waitForStarted(5000)) {
            err() << proc.errorString() << "\n";
            return 1;
        }
        auto sendObj = [&](const QJsonObject &o) {
            proc.write(QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n');
        };
        auto waitId = [&](int targetId, int timeoutMs) -> QJsonObject {
            QByteArray buf;
            const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + timeoutMs;
            while (QDateTime::currentMSecsSinceEpoch() < deadline) {
                if (proc.bytesAvailable() <= 0 && !proc.waitForReadyRead(500))
                    continue;
                buf += proc.readAllStandardOutput();
                int nl;
                while ((nl = buf.indexOf('\n')) >= 0) {
                    const QByteArray line = buf.left(nl).trimmed();
                    buf.remove(0, nl + 1);
                    const QJsonDocument doc = QJsonDocument::fromJson(line);
                    if (doc.isObject() && doc.object().value(QStringLiteral("id")).toInt(-1) == targetId)
                        return doc.object();
                }
            }
            return QJsonObject();
        };

        sendObj({ { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
                  { QStringLiteral("id"), 1 },
                  { QStringLiteral("method"), QStringLiteral("initialize") },
                  { QStringLiteral("params"), QJsonObject{ { QStringLiteral("protocolVersion"), 1 },
                                                           { QStringLiteral("clientInfo"), QJsonObject{ { QStringLiteral("name"), QStringLiteral("zabot-probe") },
                                                                                                        { QStringLiteral("version"), QStringLiteral("1") } } } } } });
        waitId(1, 15000);
        sendObj({ { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
                  { QStringLiteral("id"), 2 },
                  { QStringLiteral("method"), QStringLiteral("session/new") },
                  { QStringLiteral("params"), QJsonObject{ { QStringLiteral("cwd"), probeCwd },
                                                           { QStringLiteral("mcpServers"), QJsonArray() } } } });
        const QJsonObject sResp = waitId(2, 15000);
        const QString sid = sResp.value(QStringLiteral("result")).toObject().value(QStringLiteral("sessionId")).toString();
        if (sid.isEmpty()) {
            proc.kill();
            proc.waitForFinished(2000);
            err() << QStringLiteral("Failed to open probe session.\n");
            return 1;
        }

        // Collect models advertised by session/new.
        QSet<QString> availableModels;
        for (const QJsonValue &cv : sResp.value(QStringLiteral("result")).toObject().value(QStringLiteral("configOptions")).toArray()) {
            if (cv.toObject().value(QStringLiteral("id")).toString() == QLatin1String("model")) {
                for (const QJsonValue &ov : cv.toObject().value(QStringLiteral("options")).toArray())
                    availableModels.insert(ov.toObject().value(QStringLiteral("value")).toString());
            }
        }

        int probed = 0;
        int reqId = 10;
        QList<router::ModelEntry> updatedModels = cat.models();
        for (router::ModelEntry &me : updatedModels) {
            QString targetAlias;
            for (const QString &al : me.aliases) {
                if (availableModels.contains(al) && (filters.isEmpty() || filters.contains(me.id) || filters.contains(al))) {
                    targetAlias = al;
                    break;
                }
            }
            if (targetAlias.isEmpty())
                continue;
            const int cid = reqId++;
            sendObj({ { QStringLiteral("jsonrpc"), QStringLiteral("2.0") },
                      { QStringLiteral("id"), cid },
                      { QStringLiteral("method"), QStringLiteral("session/set_config_option") },
                      { QStringLiteral("params"), QJsonObject{ { QStringLiteral("sessionId"), sid },
                                                               { QStringLiteral("configId"), QStringLiteral("model") },
                                                               { QStringLiteral("value"), targetAlias } } } });
            const QJsonObject mr = waitId(cid, 10000);
            if (!mr.contains(QStringLiteral("result")))
                continue;
            QStringList discovered;
            for (const QJsonValue &cv : mr.value(QStringLiteral("result")).toObject().value(QStringLiteral("configOptions")).toArray()) {
                const QJsonObject co = cv.toObject();
                const QString id = co.value(QStringLiteral("id")).toString();
                if (id == QLatin1String("effort") || co.value(QStringLiteral("category")).toString() == QLatin1String("thought_level")) {
                    for (const QJsonValue &ov : co.value(QStringLiteral("options")).toArray()) {
                        const QString val = ov.toObject().value(QStringLiteral("value")).toString().trimmed().toLower();
                        if (!val.isEmpty() && !discovered.contains(val))
                            discovered << val;
                    }
                }
            }
            if (discovered.isEmpty())
                discovered << QStringLiteral("default");
            me.supportedEfforts = discovered;
            cat.upsertModel(me);
            out() << targetAlias << " -> [" << discovered.join(QStringLiteral(", ")) << "]\n";
            ++probed;
        }
        proc.kill();
        proc.waitForFinished(2000);

        QString saveErr;
        if (!cat.saveToFile(destPath, &saveErr)) {
            err() << saveErr << "\n";
            return 1;
        }
        out() << i18n::tr("catalog.probed_efforts", { QString::number(probed), destPath }) << "\n";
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

    // Commands that operate on SQLite telemetry without requiring --config.
    if (sub == QLatin1String("savings")) {
        QString dErr;
        const QString d = goals::dataRoot(&dErr);
        if (d.isEmpty()) { err() << dErr << "\n"; return 2; }
        const QString dbPath = d + QStringLiteral("/zabot.db");
        if (!QFileInfo::exists(dbPath)) {
            out() << i18n::tr("router.savings_summary", { QStringLiteral("0"), QStringLiteral("0"), QStringLiteral("0") }) << "\n";
            return 0;
        }
        store::Database ro;
        QString openErr;
        if (!ro.open(dbPath, true, false, &openErr)) {
            err() << openErr << "\n";
            return 1;
        }
        const auto sum = store::ModelTelemetryStore::summarizeSavings(ro);
        const auto rows = store::ModelTelemetryStore::loadOutcomes(ro);
        if (json) {
            QJsonObject o;
            o.insert(QStringLiteral("decisions"), sum.decisions);
            o.insert(QStringLiteral("escalations"), sum.escalations);
            o.insert(QStringLiteral("avg_savings_pct"), sum.avgSavingsPct);
            QJsonArray arr;
            for (const auto &r : rows) {
                QJsonObject roObj;
                roObj.insert(QStringLiteral("profile_id"), r.profileId);
                roObj.insert(QStringLiteral("agent_id"), r.agentId);
                roObj.insert(QStringLiteral("model"), r.model);
                roObj.insert(QStringLiteral("role"), r.role);
                roObj.insert(QStringLiteral("successes"), r.successes);
                roObj.insert(QStringLiteral("failures"), r.failures);
                roObj.insert(QStringLiteral("verify_pass"), r.verifyPass);
                roObj.insert(QStringLiteral("verify_fail"), r.verifyFail);
                roObj.insert(QStringLiteral("repair_turns"), r.repairTurns);
                roObj.insert(QStringLiteral("last_effort"), r.lastEffort);
                arr.append(roObj);
            }
            o.insert(QStringLiteral("outcomes"), arr);
            out() << QJsonDocument(o).toJson(QJsonDocument::Indented);
        } else {
            out() << i18n::tr("router.savings_summary", { QString::number(sum.decisions),
                                                         QString::number(sum.escalations),
                                                         QString::number(sum.avgSavingsPct, 'f', 1) }) << "\n";
            for (const auto &r : rows) {
                out() << "  - " << r.profileId << " [" << r.role << "]"
                      << (r.lastEffort.isEmpty() ? QString() : (QLatin1Char('@') + r.lastEffort))
                      << " ok=" << r.successes << " fail=" << r.failures
                      << " verify=" << r.verifyPass << "/" << (r.verifyPass + r.verifyFail)
                      << " repairs=" << r.repairTurns << "\n";
            }
        }
        return 0;
    }

    if (sub == QLatin1String("set-quota")) {
        const QString provOpt = takeOpt(args, QStringLiteral("--provider"));
        const QString profIdOpt = takeOpt(args, QStringLiteral("--profile-id"));
        const QString used5hOpt = takeOpt(args, QStringLiteral("--used-5h"));
        const QString usedWkOpt = takeOpt(args, QStringLiteral("--used-weekly"));
        const QString headroomOpt = takeOpt(args, QStringLiteral("--headroom"));
        if (provOpt.isEmpty() && profIdOpt.isEmpty()) {
            err() << i18n::tr("cli.usage_hint") << "\n";
            return 1;
        }
        QString dErr;
        const QString d = goals::dataRoot(&dErr);
        if (d.isEmpty()) { err() << dErr << "\n"; return 2; }
        const QString qp = router::QuotaFeed::defaultPath(d);
        QList<router::QuotaWindow> wins = QFileInfo::exists(qp) ? router::QuotaFeed::loadFromFile(qp) : QList<router::QuotaWindow>();
        router::QuotaWindow w;
        w.provider = provOpt.trimmed().toLower();
        w.profileId = profIdOpt.trimmed();
        if (!used5hOpt.isEmpty()) w.used5hPct = used5hOpt.toDouble();
        if (!usedWkOpt.isEmpty()) w.usedWeeklyPct = usedWkOpt.toDouble();
        if (!headroomOpt.isEmpty()) w.explicitHeadroom = headroomOpt.toDouble();
        bool replaced = false;
        for (router::QuotaWindow &cur : wins) {
            if ((!w.profileId.isEmpty() && cur.profileId == w.profileId)
                || (w.profileId.isEmpty() && cur.profileId.isEmpty() && cur.provider == w.provider)) {
                cur = w;
                replaced = true;
                break;
            }
        }
        if (!replaced)
            wins.append(w);
        QString sErr;
        if (!router::QuotaFeed::saveToFile(qp, wins, &sErr)) { err() << sErr << "\n"; return 1; }
        const QString label = !w.profileId.isEmpty() ? w.profileId : w.provider;
        out() << i18n::tr("router.quota_updated", { label, QString::number(w.effectiveHeadroom() * 100.0, 'f', 0) }) << "\n";
        return 0;
    }

    if (sub == QLatin1String("init")) {
        const bool doProbe = takeFlag(args, QStringLiteral("--probe"));
        const QString outCfg = takeOpt(args, QStringLiteral("--out"));
        if (doProbe) {
            QStringList probeArgs{ QStringLiteral("probe-efforts") };
            runCatalogCommand(probeArgs);
        }
        const auto defCfg = orchestrator::defaultOrchestratorConfig(QDir::currentPath(), QStringLiteral("Descreva a meta aqui"));
        QJsonObject root;
        root.insert(QStringLiteral("name"), defCfg.name);
        root.insert(QStringLiteral("project"), defCfg.projectPath);
        root.insert(QStringLiteral("goal"), defCfg.goal);
        root.insert(QStringLiteral("auto"), QJsonObject{ { QStringLiteral("enabled"), true },
                                                        { QStringLiteral("profile"), QStringLiteral("value") },
                                                        { QStringLiteral("consider_effort"), true } });
        QJsonObject agentsObj;
        for (const auto &pe : defCfg.profiles) {
            agentsObj.insert(pe.profile.id, QJsonObject{
                { QStringLiteral("agent"), pe.profile.agent },
                { QStringLiteral("command"), pe.profile.command },
                { QStringLiteral("args"), QJsonArray::fromStringList(pe.profile.args) },
                { QStringLiteral("model"), pe.profile.model }
            });
        }
        root.insert(QStringLiteral("agents"), agentsObj);
        const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
        if (!outCfg.isEmpty()) {
            QFile f(outCfg);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) { err() << f.errorString() << "\n"; return 1; }
            f.write(bytes);
        } else {
            out() << QString::fromUtf8(bytes);
        }
        return 0;
    }

    if (sub == QLatin1String("calibrate")) {
        if (args.isEmpty()) { err() << i18n::tr("cli.usage_hint") << "\n"; return 1; }
        const QString journalPath = args.first();
        QFile jf(journalPath);
        if (!jf.open(QIODevice::ReadOnly)) {
            err() << jf.errorString() << "\n";
            return 1;
        }
        QString dErr;
        const QString d = goals::dataRoot(&dErr);
        if (d.isEmpty()) { err() << dErr << "\n"; return 2; }
        QDir().mkpath(d);
        QDir().mkpath(d + QStringLiteral("/backups"));
        store::StoreWriter writer;
        QString wErr;
        if (!writer.open(d + QStringLiteral("/zabot.db"), d + QStringLiteral("/backups"), &wErr)) {
            err() << wErr << "\n";
            return 1;
        }
        int decisions = 0;
        int outcomes = 0;
        QHash<QString, QString> taskProfile;
        QHash<QString, QString> taskAgent;
        QHash<QString, QString> taskModel;
        QHash<QString, QString> taskRole;
        QHash<QString, QString> taskEffort;
        while (!jf.atEnd()) {
            const QByteArray raw = jf.readLine().trimmed();
            if (raw.isEmpty())
                continue;
            const QJsonDocument doc = QJsonDocument::fromJson(raw);
            if (!doc.isObject())
                continue;
            const QJsonObject ev = doc.object();
            const QString type = ev.value(QStringLiteral("type")).toString();
            const QString stream = ev.value(QStringLiteral("stream_id")).toString(ev.value(QStringLiteral("stream")).toString());
            const QJsonObject payload = ev.value(QStringLiteral("payload")).toObject();
            if (type == QLatin1String("router.decision_recorded")) {
                store::EventInput ei;
                ei.type = type;
                ei.streamId = stream;
                ei.payload = payload;
                writer.appendEventSync(std::move(ei));
                ++decisions;
                if (stream.startsWith(QLatin1String("task:"))) {
                    taskProfile.insert(stream, payload.value(QStringLiteral("selected_profile")).toString());
                    taskAgent.insert(stream, payload.value(QStringLiteral("selected_agent")).toString());
                    taskModel.insert(stream, payload.value(QStringLiteral("selected_model")).toString());
                    taskRole.insert(stream, payload.value(QStringLiteral("role")).toString(QStringLiteral("implement")));
                    taskEffort.insert(stream, payload.value(QStringLiteral("selected_effort")).toString());
                }
            } else if (type == QLatin1String("router.escalated")) {
                store::EventInput ei;
                ei.type = type;
                ei.streamId = stream;
                ei.payload = payload;
                writer.appendEventSync(std::move(ei));
            } else if (type == QLatin1String("orchestration.task_finished") && taskProfile.contains(stream)) {
                const bool ok = (payload.value(QStringLiteral("status")).toString() == QLatin1String("completed"));
                const QString prof = taskProfile.value(stream);
                const QString ag = taskAgent.value(stream);
                const QString mod = taskModel.value(stream);
                const QString rl = taskRole.value(stream);
                const QString ef = taskEffort.value(stream);
                writer.execWriteSync([&](store::Database &db, QString *e) {
                    return store::ModelTelemetryStore::recordEffortOutcome(db, prof, ag, mod, rl, ef, ok, true, ok, 0, 0, 0, e);
                });
                ++outcomes;
            }
        }
        writer.close();
        out() << i18n::tr("router.calibrated", { journalPath, QString::number(decisions), QString::number(outcomes) }) << "\n";
        return 0;
    }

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
    hydrateQuotas(router);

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
