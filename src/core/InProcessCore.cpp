#include "InProcessCore.h"

#include "dev/DevService.h"
#include "goals/GoalControl.h"
#include "i18n/Translator.h"
#include "router/AgentRouter.h"
#include "router/ModelCatalog.h"
#include "router/ModelScoringEngine.h"
#include "router/QuotaFeed.h"
#include "store/LegacyImporter.h"
#include "store/ModelTelemetryStore.h"

#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>

namespace zabot::core {

InProcessCore::InProcessCore(QObject *parent)
    : CoreApi(parent)
{
    connect(&m_writer, &store::StoreWriter::eventCommitted, this,
            [this](const store::EventRecord &rec) {
        emit eventReceived(eventToJson(rec));
    }, Qt::QueuedConnection);
}

InProcessCore::~InProcessCore()
{
    shutdown();
}

bool InProcessCore::init(const QString &dataDir, const QString &projectRoot,
                         const QString &managedPolicyDir, QString *error)
{
    m_dataDir = QDir::cleanPath(dataDir);
    m_projectRoot = projectRoot;
    m_dbPath = m_dataDir + QStringLiteral("/zabot.db");
    m_backupDir = m_dataDir + QStringLiteral("/backups");
    QDir().mkpath(m_dataDir);
    QDir().mkpath(m_backupDir);

    if (!m_writer.open(m_dbPath, m_backupDir, error))
        return false;

    m_blobs = std::make_unique<store::BlobStore>(m_dataDir);
    m_vault = std::make_unique<secrets::SecretVault>(m_dataDir);

    m_policy.setManagedDir(managedPolicyDir);
    m_policy.setProjectRoot(projectRoot);
    QString polErr;
    m_policy.reload(&polErr); // Missing /etc/zabot-orq/policy.d is non-fatal.

    store::Database ro;
    if (openReadDb(ro, nullptr))
        m_policy.reloadFromDb(ro);

    m_dev = std::make_unique<dev::DevService>(m_writer, m_policy, m_vault.get(), m_dataDir);
    connect(m_dev.get(), &dev::DevService::ephemeral, this, &InProcessCore::eventReceived);

    m_initialized = true;
    emit connectionStateChanged(true);
    return true;
}

void InProcessCore::shutdown()
{
    if (!m_initialized)
        return;
    m_dev.reset(); // ends the agents of the sessions first
    m_writer.flush(3000);
    m_writer.close();
    m_initialized = false;
    emit connectionStateChanged(false);
}

void InProcessCore::setDraining(bool draining)
{
    m_draining = draining;
    store::EventInput ev;
    ev.type = draining ? QStringLiteral("daemon.draining") : QStringLiteral("daemon.resumed");
    ev.streamId = QStringLiteral("daemon");
    m_writer.enqueueEvent(std::move(ev));
}

qint64 InProcessCore::latestSeq() const
{
    return m_writer.latestSeq();
}

bool InProcessCore::openReadDb(store::Database &db, QString *error) const
{
    return db.open(m_dbPath, true, false, error);
}

QJsonObject InProcessCore::eventToJson(const store::EventRecord &rec)
{
    QJsonObject o;
    o.insert(QStringLiteral("seq"), rec.seq);
    o.insert(QStringLiteral("event_id"), rec.eventId);
    o.insert(QStringLiteral("type"), rec.type);
    o.insert(QStringLiteral("version"), rec.version);
    o.insert(QStringLiteral("stream_id"), rec.streamId);
    o.insert(QStringLiteral("stream_version"), rec.streamVersion);
    o.insert(QStringLiteral("recorded_at_ms"), rec.recordedAtMs);
    o.insert(QStringLiteral("prev_hash"), rec.prevHash);
    o.insert(QStringLiteral("hash"), rec.hash);
    const QJsonDocument pd = QJsonDocument::fromJson(rec.payloadJson.toUtf8());
    o.insert(QStringLiteral("payload"), pd.isObject() ? pd.object() : QJsonObject());
    return o;
}

void InProcessCore::call(const QString &method, const QJsonObject &params, Callback cb)
{
    auto ok = [&](const QJsonObject &res) { if (cb) cb(true, res, 0, QString()); };
    auto fail = [&](int code, const QString &msg) { if (cb) cb(false, QJsonObject(), code, msg); };

    if (!m_initialized && method != QLatin1String("core/ping")) {
        fail(-32000, i18n::tr("store.not_open"));
        return;
    }

    if (method == QLatin1String("core/hello")) {
        const int reqMajor = params.value(QStringLiteral("protocol_major")).toInt(kCoreRpcMajorVersion);
        if (reqMajor != kCoreRpcMajorVersion) {
            fail(kErrVersionMismatch,
                 i18n::tr("daemon.version_mismatch", { QString::number(reqMajor), QString::number(kCoreRpcMajorVersion) }));
            return;
        }
        const QString reqLang = params.value(QStringLiteral("lang")).toString();
        if (!reqLang.isEmpty())
            i18n::Translator::setLanguageCode(reqLang);
        QJsonObject res;
        res.insert(QStringLiteral("protocol_major"), kCoreRpcMajorVersion);
        res.insert(QStringLiteral("protocol_minor"), kCoreRpcMinorVersion);
        res.insert(QStringLiteral("lang"), i18n::Translator::currentCode());
        res.insert(QStringLiteral("latest_seq"), latestSeq());
        res.insert(QStringLiteral("draining"), m_draining);
        res.insert(QStringLiteral("vault_backend"), m_vault ? m_vault->backendName() : QStringLiteral("unavailable"));
        ok(res);
        return;
    }

    if (method == QLatin1String("core/ping")) {
        QJsonObject res;
        res.insert(QStringLiteral("pong"), true);
        res.insert(QStringLiteral("ts_ms"), QDateTime::currentMSecsSinceEpoch());
        res.insert(QStringLiteral("lang"), i18n::Translator::currentCode());
        res.insert(QStringLiteral("draining"), m_draining);
        ok(res);
        return;
    }

    if (method == QLatin1String("core/set_lang")) {
        const QString code = params.value(QStringLiteral("lang")).toString();
        if (!i18n::Translator::setLanguageCode(code)) {
            fail(-32602, i18n::tr("cli.invalid_lang", { code }));
            return;
        }
        QJsonObject res;
        res.insert(QStringLiteral("lang"), i18n::Translator::currentCode());
        ok(res);
        return;
    }

    if (method == QLatin1String("core/drain")) {
        const bool enable = params.value(QStringLiteral("enable")).toBool(true);
        setDraining(enable);
        QJsonObject res;
        res.insert(QStringLiteral("draining"), m_draining);
        res.insert(QStringLiteral("message"), i18n::tr(enable ? "daemon.draining" : "daemon.resumed"));
        ok(res);
        return;
    }

    if (method == QLatin1String("state/snapshot")) {
        QJsonObject res;
        res.insert(QStringLiteral("latest_seq"), latestSeq());
        res.insert(QStringLiteral("draining"), m_draining);
        res.insert(QStringLiteral("lang"), i18n::Translator::currentCode());
        res.insert(QStringLiteral("policy_rule_count"), m_policy.rules().size());
        res.insert(QStringLiteral("vault_backend"), m_vault ? m_vault->backendName() : QStringLiteral("unavailable"));
        res.insert(QStringLiteral("goals"), goals::control::goalStatusJson());
        ok(res);
        return;
    }

    if (method == QLatin1String("events/subscribe")) {
        const qint64 afterSeq = qint64(params.value(QStringLiteral("after_seq")).toDouble(0));
        const int limit = qBound(1, params.value(QStringLiteral("limit")).toInt(200), 500);
        const QString streamId = params.value(QStringLiteral("stream_id")).toString();
        const auto evs = m_writer.readEventsSince(afterSeq, limit, streamId);
        QJsonArray arr;
        qint64 last = afterSeq;
        for (const auto &r : evs) {
            arr.append(eventToJson(r));
            last = qMax(last, r.seq);
        }
        QJsonObject res;
        res.insert(QStringLiteral("events"), arr);
        res.insert(QStringLiteral("last_seq"), last);
        res.insert(QStringLiteral("has_more"), evs.size() == limit);
        ok(res);
        return;
    }

    if (method == QLatin1String("goals/status")) {
        ok(goals::control::goalStatusJson(params.value(QStringLiteral("run_id")).toString()));
        return;
    }
    if (method == QLatin1String("goals/stop")) {
        ok(goals::control::requestGoalStop(params.value(QStringLiteral("run_id")).toString(),
                                           params.value(QStringLiteral("reason")).toString()));
        return;
    }

    if (method == QLatin1String("policy/check")) {
        const QString action = params.value(QStringLiteral("action")).toString();
        const QString target = params.value(QStringLiteral("target")).toString();
        const QString agentId = params.value(QStringLiteral("agent_id")).toString();
        const QString sessionId = params.value(QStringLiteral("session_id")).toString();
        const auto d = m_policy.evaluate(action, target, agentId, sessionId);
        QJsonObject res;
        res.insert(QStringLiteral("effect"), policy::PolicyEngine::effectName(d.effect));
        res.insert(QStringLiteral("layer"), policy::PolicyEngine::layerName(d.layer));
        res.insert(QStringLiteral("rule_id"), d.ruleId);
        res.insert(QStringLiteral("locked"), d.locked);
        res.insert(QStringLiteral("is_default"), d.isDefault);
        res.insert(QStringLiteral("reason"), d.reason);
        ok(res);
        return;
    }

    if (method == QLatin1String("policy/rules")) {
        QJsonArray arr;
        for (const auto &r : m_policy.rules()) {
            QJsonObject o;
            o.insert(QStringLiteral("rule_id"), r.ruleId);
            o.insert(QStringLiteral("layer"), policy::PolicyEngine::layerName(r.layer));
            o.insert(QStringLiteral("effect"), policy::PolicyEngine::effectName(r.effect));
            o.insert(QStringLiteral("action"), r.action);
            o.insert(QStringLiteral("target"), r.target);
            o.insert(QStringLiteral("scope"), r.scope);
            arr.append(o);
        }
        QJsonObject res;
        res.insert(QStringLiteral("rules"), arr);
        ok(res);
        return;
    }

    if (method == QLatin1String("policy/add")) {
        policy::PolicyRule r;
        r.ruleId = params.value(QStringLiteral("rule_id")).toString();
        r.layer = policy::PolicyEngine::parseLayer(params.value(QStringLiteral("layer")).toString(QStringLiteral("project")));
        r.effect = policy::PolicyEngine::parseEffect(params.value(QStringLiteral("effect")).toString(QStringLiteral("ask")));
        r.action = params.value(QStringLiteral("action")).toString();
        r.target = params.value(QStringLiteral("target")).toString(QStringLiteral("*"));
        r.scope = params.value(QStringLiteral("scope")).toString();
        QString err;
        const bool added = m_writer.execWriteSync([&](store::Database &db, QString *e) {
            return m_policy.addRule(r, &db, e);
        }, &err);
        if (!added) {
            fail(kErrPolicyDenied, err);
            return;
        }
        store::EventInput ev;
        ev.type = QStringLiteral("policy.rule_added");
        ev.streamId = QStringLiteral("policy");
        ev.payload.insert(QStringLiteral("action"), r.action);
        ev.payload.insert(QStringLiteral("effect"), policy::PolicyEngine::effectName(r.effect));
        ev.payload.insert(QStringLiteral("layer"), policy::PolicyEngine::layerName(r.layer));
        m_writer.enqueueEvent(std::move(ev));
        QJsonObject res;
        res.insert(QStringLiteral("ok"), true);
        res.insert(QStringLiteral("message"), i18n::tr("policy.rule_added", { r.action }));
        ok(res);
        return;
    }

    if (method == QLatin1String("policy/remove")) {
        const QString id = params.value(QStringLiteral("rule_id")).toString();
        QString err;
        const bool removed = m_writer.execWriteSync([&](store::Database &db, QString *e) {
            return m_policy.removeRule(id, &db, e);
        }, &err);
        if (!removed) {
            fail(kErrPolicyDenied, err);
            return;
        }
        QJsonObject res;
        res.insert(QStringLiteral("ok"), true);
        ok(res);
        return;
    }

    if (method == QLatin1String("audit/verify")) {
        store::Database ro;
        QString err;
        if (!openReadDb(ro, &err)) {
            fail(-32000, err);
            return;
        }
        const auto vr = audit::AuditLog::verifyChain(ro);
        QJsonObject res;
        res.insert(QStringLiteral("ok"), vr.ok);
        res.insert(QStringLiteral("checked_count"), vr.checkedCount);
        res.insert(QStringLiteral("last_seq"), vr.lastSeq);
        res.insert(QStringLiteral("last_hash"), vr.lastHash);
        res.insert(QStringLiteral("broken_seq"), vr.brokenSeq);
        res.insert(QStringLiteral("message"), vr.message);
        ok(res);
        return;
    }

    if (method == QLatin1String("audit/export")) {
        store::Database ro;
        QString err;
        if (!openReadDb(ro, &err)) {
            fail(-32000, err);
            return;
        }
        const QString format = params.value(QStringLiteral("format")).toString(QStringLiteral("jsonl")).toLower();
        const QString outPath = params.value(QStringLiteral("out")).toString();
        const qint64 sinceSeq = qint64(params.value(QStringLiteral("since_seq")).toDouble(0));
        int count = 0;
        bool done = false;
        if (format == QLatin1String("otlp"))
            done = audit::AuditLog::exportOtlpJson(ro, outPath, sinceSeq, &count, &err);
        else if (format == QLatin1String("journald"))
            done = audit::AuditLog::exportJournald(ro, 200, sinceSeq, &count, &err);
        else
            done = audit::AuditLog::exportJsonl(ro, outPath, sinceSeq, &count, &err);
        if (!done) {
            fail(-32000, err);
            return;
        }
        QJsonObject res;
        res.insert(QStringLiteral("ok"), true);
        res.insert(QStringLiteral("exported"), count);
        ok(res);
        return;
    }

    if (method == QLatin1String("audit/purge")) {
        const int days = params.value(QStringLiteral("days")).toInt(30);
        const bool purgeEvents = params.value(QStringLiteral("purge_events")).toBool(false);
        audit::PurgeResult pr;
        m_writer.execWriteSync([&](store::Database &db, QString *) {
            pr = audit::AuditLog::purgeOlderThanDays(db, *m_blobs, days, purgeEvents);
            return pr.ok;
        });
        if (!pr.ok) {
            fail(-32000, pr.error);
            return;
        }
        QJsonObject res;
        res.insert(QStringLiteral("ok"), true);
        res.insert(QStringLiteral("snapshots_deleted"), pr.snapshotsDeleted);
        res.insert(QStringLiteral("metrics_deleted"), pr.metricsDeleted);
        res.insert(QStringLiteral("outbox_deleted"), pr.outboxDeleted);
        res.insert(QStringLiteral("events_deleted"), pr.eventsDeleted);
        res.insert(QStringLiteral("blobs_deleted"), pr.blobsDeleted);
        res.insert(QStringLiteral("anchor_seq"), pr.anchorSeq);
        ok(res);
        return;
    }

    if (method == QLatin1String("store/backup")) {
        const QString dest = params.value(QStringLiteral("dest")).toString();
        QString err;
        if (!m_writer.backupTo(dest, &err)) {
            fail(-32000, err);
            return;
        }
        QJsonObject res;
        res.insert(QStringLiteral("ok"), true);
        res.insert(QStringLiteral("dest"), dest);
        ok(res);
        return;
    }

    if (method == QLatin1String("store/import_legacy")) {
        const QString legacyDir = params.value(QStringLiteral("legacy_dir")).toString();
        const auto rep = store::LegacyImporter::importFrom(legacyDir, m_writer, m_dataDir);
        if (!rep.ok) {
            fail(-32000, rep.error);
            return;
        }
        QJsonObject res;
        res.insert(QStringLiteral("ok"), true);
        res.insert(QStringLiteral("topics"), rep.topics);
        res.insert(QStringLiteral("messages"), rep.messages);
        res.insert(QStringLiteral("runs"), rep.runs);
        res.insert(QStringLiteral("blobs"), rep.blobs);
        res.insert(QStringLiteral("skipped"), rep.skipped);
        QJsonArray warns;
        for (const QString &w : rep.warnings)
            warns.append(w);
        res.insert(QStringLiteral("warnings"), warns);
        ok(res);
        return;
    }

    if (method == QLatin1String("events/append")) {
        if (m_draining) {
            fail(kErrDraining, i18n::tr("daemon.draining"));
            return;
        }
        store::EventInput ev;
        ev.type = params.value(QStringLiteral("type")).toString(QStringLiteral("system.note"));
        ev.streamId = params.value(QStringLiteral("stream_id")).toString(QStringLiteral("system"));
        ev.payload = params.value(QStringLiteral("payload")).toObject();
        store::EventRecord rec;
        QString err;
        if (!m_writer.appendEventSync(std::move(ev), &rec, &err)) {
            fail(-32000, err);
            return;
        }
        ok(eventToJson(rec));
        return;
    }

    if (method == QLatin1String("router/catalog")) {
        router::ModelCatalog cat;
        const QString userCat = router::ModelCatalog::defaultUserCatalogPath();
        const QString bundledCat = router::ModelCatalog::bundledCatalogPath();
        if (!userCat.isEmpty() && QFileInfo::exists(userCat))
            cat.loadFromFile(userCat);
        else if (!bundledCat.isEmpty())
            cat.loadFromFile(bundledCat);
        ok(cat.toJson());
        return;
    }

    if (method == QLatin1String("router/savings")) {
        store::Database ro;
        QString err;
        if (!openReadDb(ro, &err)) {
            fail(-32000, err);
            return;
        }
        const auto s = store::ModelTelemetryStore::summarizeSavings(ro);
        QJsonObject res;
        res.insert(QStringLiteral("decisions"), s.decisions);
        res.insert(QStringLiteral("escalations"), s.escalations);
        res.insert(QStringLiteral("avg_savings_pct"), s.avgSavingsPct);
        ok(res);
        return;
    }

    if (method == QLatin1String("router/quota")) {
        const QString qPath = router::QuotaFeed::defaultPath(m_dataDir);
        const auto wins = router::QuotaFeed::loadFromFile(qPath);
        ok(router::QuotaFeed::toJson(wins));
        return;
    }

    if (method == QLatin1String("router/set_quota")) {
        const auto wins = router::QuotaFeed::parseJson(params);
        const QString qPath = router::QuotaFeed::defaultPath(m_dataDir);
        QString err;
        if (!router::QuotaFeed::saveToFile(qPath, wins, &err)) {
            fail(-32000, err);
            return;
        }
        store::EventInput ev;
        ev.type = QStringLiteral("router.quota_updated");
        ev.streamId = QStringLiteral("router");
        ev.payload.insert(QStringLiteral("windows_count"), wins.size());
        m_writer.enqueueEvent(std::move(ev));
        ok(router::QuotaFeed::toJson(wins));
        return;
    }

    if (m_dev && m_dev->call(method, params, cb ? cb : [](bool, const QJsonObject &, int, const QString &) {}))
        return;

    fail(-32601, i18n::tr("acp.method_unsupported", { method }));
}

} // namespace zabot::core
