#include "EnterpriseCommands.h"

#include "client/SshTunnel.h"
#include "core/audit/AuditLog.h"
#include "core/goals/GoalSpec.h"
#include "core/goals/RunStore.h"
#include "core/i18n/Translator.h"
#include "core/policy/PolicyEngine.h"
#include "core/scm/ScmProvider.h"
#include "core/secrets/SecretVault.h"
#include "core/store/BlobStore.h"
#include "core/store/Database.h"
#include "core/store/LegacyImporter.h"
#include "core/store/Migrator.h"
#include "core/store/StoreWriter.h"
#include "daemon/RpcServer.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTextStream>
#include <QTimer>

#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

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

bool takeFlag(QStringList &args, const QString &name)
{
    return args.removeAll(name) > 0;
}

QString dataDirPath(QString *error = nullptr)
{
    return goals::dataRoot(error);
}

QString dbPathFor(const QString &dataDir)
{
    return dataDir + QStringLiteral("/zabot.db");
}

QString backupDirFor(const QString &dataDir)
{
    return dataDir + QStringLiteral("/backups");
}

// One-shot blocking Unix socket RPC helper strictly for the CLI tool (never UI thread, INV-04).
bool rpcCallBlocking(const QString &socketPath, const QString &method, const QJsonObject &params,
                     QJsonObject *outResp, QString *error)
{
    const QByteArray pathBytes = socketPath.toLocal8Bit();
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    if (static_cast<size_t>(pathBytes.size()) >= sizeof(addr.sun_path)) {
        if (error) *error = QStringLiteral("Socket path too long");
        return false;
    }
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        if (error) *error = QString::fromLocal8Bit(strerror(errno));
        return false;
    }
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, pathBytes.constData(), static_cast<size_t>(pathBytes.size()));
    if (::connect(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) != 0) {
        if (error) *error = i18n::tr("daemon.unreachable", { socketPath, QString::fromLocal8Bit(strerror(errno)) });
        ::close(fd);
        return false;
    }

    QJsonObject req;
    req.insert(QStringLiteral("jsonrpc"), QStringLiteral("2.0"));
    req.insert(QStringLiteral("id"), 1);
    req.insert(QStringLiteral("method"), method);
    req.insert(QStringLiteral("params"), params);
    const QByteArray wire = QJsonDocument(req).toJson(QJsonDocument::Compact) + '\n';
    ssize_t sent = 0;
    while (sent < wire.size()) {
        const ssize_t n = ::send(fd, wire.constData() + sent, static_cast<size_t>(wire.size() - sent), MSG_NOSIGNAL);
        if (n <= 0) {
            if (error) *error = QString::fromLocal8Bit(strerror(errno));
            ::close(fd);
            return false;
        }
        sent += n;
    }

    QByteArray resp;
    char buf[4096];
    while (!resp.contains('\n')) {
        const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0)
            break;
        resp.append(buf, int(n));
    }
    ::close(fd);

    const int nl = resp.indexOf('\n');
    const QByteArray line = (nl >= 0) ? resp.left(nl) : resp;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(line, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("Invalid daemon response");
        return false;
    }
    if (outResp)
        *outResp = doc.object();
    return true;
}

bool ensureMigratedWriter(store::StoreWriter &writer, QString *dataDirOut, QString *error)
{
    const QString d = dataDirPath(error);
    if (d.isEmpty())
        return false;
    QDir().mkpath(d);
    QDir().mkpath(backupDirFor(d));
    if (!writer.open(dbPathFor(d), backupDirFor(d), error))
        return false;
    if (dataDirOut) *dataDirOut = d;
    return true;
}

} // namespace

int runDaemonCommand(QStringList args)
{
    const QString socketOpt = takeOpt(args, QStringLiteral("--socket"));
    const QString sshHost = takeOpt(args, QStringLiteral("--ssh"));
    const QString remoteSockOpt = takeOpt(args, QStringLiteral("--remote-socket"));
    const bool json = takeFlag(args, QStringLiteral("--json"));
    QString socket = socketOpt.isEmpty() ? daemon::RpcServer::defaultSocketPath() : socketOpt;
    if (args.isEmpty()) {
        err() << i18n::tr("cli.usage_hint") << "\n";
        return 1;
    }

    std::unique_ptr<client::SshTunnel> tunnel;
    if (!sshHost.isEmpty()) {
        const QString remoteSock = remoteSockOpt.isEmpty()
            ? QStringLiteral("/run/user/1000/zabot-orq/core.sock") : remoteSockOpt;
        socket = QDir::tempPath() + QStringLiteral("/zabot-ssh-%1.sock").arg(QCoreApplication::applicationPid());
        tunnel = std::make_unique<client::SshTunnel>();
        QString tErr;
        QEventLoop loop;
        bool ready = false;
        QString failMsg;
        QObject::connect(tunnel.get(), &client::SshTunnel::ready, &loop, [&](const QString &) {
            ready = true;
            loop.quit();
        });
        QObject::connect(tunnel.get(), &client::SshTunnel::failed, &loop, [&](const QString &msg) {
            failMsg = msg;
            loop.quit();
        });
        QTimer::singleShot(12000, &loop, &QEventLoop::quit);
        if (!tunnel->start(sshHost, remoteSock, socket, &tErr)) {
            err() << tErr << "\n";
            return 1;
        }
        loop.exec();
        if (!ready) {
            err() << (failMsg.isEmpty() ? i18n::tr("ssh.tunnel_failed", { sshHost, QStringLiteral("timeout") }) : failMsg) << "\n";
            return 1;
        }
    }

    const QString sub = args.first();
    QString method;
    QJsonObject params;
    if (sub == QLatin1String("ping")) {
        method = QStringLiteral("core/ping");
    } else if (sub == QLatin1String("status")) {
        method = QStringLiteral("state/snapshot");
    } else if (sub == QLatin1String("drain")) {
        method = QStringLiteral("core/drain");
        params.insert(QStringLiteral("enable"), !takeFlag(args, QStringLiteral("--resume")));
    } else if (sub == QLatin1String("stop")) {
        method = QStringLiteral("core/shutdown");
    } else {
        err() << i18n::tr("cli.usage_hint") << "\n";
        return 1;
    }

    QJsonObject resp;
    QString rpcErr;
    if (!rpcCallBlocking(socket, method, params, &resp, &rpcErr)) {
        err() << rpcErr << "\n";
        return 1;
    }
    if (resp.contains(QStringLiteral("error"))) {
        err() << resp.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString() << "\n";
        return 1;
    }
    const QJsonObject res = resp.value(QStringLiteral("result")).toObject();
    if (json) {
        out() << QJsonDocument(res).toJson(QJsonDocument::Indented);
    } else {
        out() << QJsonDocument(res).toJson(QJsonDocument::Compact) << "\n";
    }
    return 0;
}

int runAuditCommand(QStringList args)
{
    if (args.isEmpty()) {
        err() << i18n::tr("cli.usage_hint") << "\n";
        return 1;
    }
    const QString sub = args.takeFirst();
    const bool json = takeFlag(args, QStringLiteral("--json"));
    const QString format = takeOpt(args, QStringLiteral("--format"));
    const QString outPath = takeOpt(args, QStringLiteral("--out"));
    const QString daysStr = takeOpt(args, QStringLiteral("--days"));
    const bool purgeEvents = takeFlag(args, QStringLiteral("--purge-events"));

    QString dirErr;
    const QString dataDir = dataDirPath(&dirErr);
    if (dataDir.isEmpty()) {
        err() << dirErr << "\n";
        return 2;
    }
    const QString dbPath = dbPathFor(dataDir);

    if (sub == QLatin1String("verify")) {
        store::Database ro;
        QString e;
        if (!ro.open(dbPath, true, false, &e)) {
            err() << e << "\n";
            return 1;
        }
        const auto vr = audit::AuditLog::verifyChain(ro);
        if (json) {
            QJsonObject o;
            o.insert(QStringLiteral("ok"), vr.ok);
            o.insert(QStringLiteral("checked_count"), vr.checkedCount);
            o.insert(QStringLiteral("last_seq"), vr.lastSeq);
            o.insert(QStringLiteral("last_hash"), vr.lastHash);
            o.insert(QStringLiteral("broken_seq"), vr.brokenSeq);
            o.insert(QStringLiteral("expected_hash"), vr.expectedHash);
            o.insert(QStringLiteral("actual_hash"), vr.actualHash);
            o.insert(QStringLiteral("message"), vr.message);
            out() << QJsonDocument(o).toJson(QJsonDocument::Indented);
        } else {
            (vr.ok ? out() : err()) << vr.message << "\n";
        }
        return vr.ok ? 0 : 1;
    }

    if (sub == QLatin1String("export")) {
        store::Database ro;
        QString e;
        if (!ro.open(dbPath, true, false, &e)) {
            err() << e << "\n";
            return 1;
        }
        const QString fmt = format.isEmpty() ? QStringLiteral("jsonl") : format.toLower();
        int count = 0;
        bool ok = false;
        if (fmt == QLatin1String("otlp")) {
            if (outPath.isEmpty()) { err() << i18n::tr("cli.usage_hint") << "\n"; return 1; }
            ok = audit::AuditLog::exportOtlpJson(ro, outPath, 0, &count, &e);
        } else if (fmt == QLatin1String("journald")) {
            ok = audit::AuditLog::exportJournald(ro, 200, 0, &count, &e);
        } else {
            if (outPath.isEmpty()) { err() << i18n::tr("cli.usage_hint") << "\n"; return 1; }
            ok = audit::AuditLog::exportJsonl(ro, outPath, 0, &count, &e);
        }
        if (!ok) {
            err() << e << "\n";
            return 1;
        }
        out() << i18n::tr("audit.exported", { QString::number(count), fmt }) << "\n";
        return 0;
    }

    if (sub == QLatin1String("purge")) {
        const int days = daysStr.isEmpty() ? 30 : daysStr.toInt();
        store::StoreWriter writer;
        QString d, e;
        if (!ensureMigratedWriter(writer, &d, &e)) {
            err() << e << "\n";
            return 1;
        }
        store::BlobStore blobs(d);
        audit::PurgeResult pr;
        writer.execWriteSync([&](store::Database &db, QString *) {
            pr = audit::AuditLog::purgeOlderThanDays(db, blobs, days, purgeEvents);
            return pr.ok;
        });
        if (!pr.ok) {
            err() << pr.error << "\n";
            return 1;
        }
        out() << i18n::tr("audit.purged", { QString::number(pr.snapshotsDeleted),
                                           QString::number(pr.metricsDeleted),
                                           QString::number(pr.eventsDeleted),
                                           QString::number(pr.blobsDeleted) }) << "\n";
        return 0;
    }

    err() << i18n::tr("cli.usage_hint") << "\n";
    return 1;
}

int runBackupCommand(QStringList args)
{
    if (args.size() != 1) {
        err() << i18n::tr("cli.usage_hint") << "\n";
        return 1;
    }
    store::StoreWriter writer;
    QString d, e;
    if (!ensureMigratedWriter(writer, &d, &e)) {
        err() << e << "\n";
        return 1;
    }
    if (!writer.backupTo(args.first(), &e)) {
        err() << e << "\n";
        return 1;
    }
    out() << i18n::tr("store.backup_ok", { args.first() }) << "\n";
    return 0;
}

int runRestoreCommand(QStringList args)
{
    const QString destOpt = takeOpt(args, QStringLiteral("--dest"));
    if (args.size() != 1) {
        err() << i18n::tr("cli.usage_hint") << "\n";
        return 1;
    }
    QString e;
    const QString d = dataDirPath(&e);
    if (d.isEmpty()) {
        err() << e << "\n";
        return 2;
    }
    const QString dest = destOpt.isEmpty() ? dbPathFor(d) : destOpt;
    if (!store::Database::restoreFrom(args.first(), dest, &e)) {
        err() << e << "\n";
        return 1;
    }
    out() << i18n::tr("store.restore_ok", { dest }) << "\n";
    return 0;
}

int runImportLegacyCommand(QStringList args)
{
    const bool json = takeFlag(args, QStringLiteral("--json"));
    if (args.size() != 1) {
        err() << i18n::tr("cli.usage_hint") << "\n";
        return 1;
    }
    store::StoreWriter writer;
    QString d, e;
    if (!ensureMigratedWriter(writer, &d, &e)) {
        err() << e << "\n";
        return 1;
    }
    const auto rep = store::LegacyImporter::importFrom(args.first(), writer, d);
    if (!rep.ok) {
        err() << rep.error << "\n";
        return 1;
    }
    if (json) {
        QJsonObject o;
        o.insert(QStringLiteral("ok"), true);
        o.insert(QStringLiteral("topics"), rep.topics);
        o.insert(QStringLiteral("messages"), rep.messages);
        o.insert(QStringLiteral("runs"), rep.runs);
        o.insert(QStringLiteral("blobs"), rep.blobs);
        o.insert(QStringLiteral("skipped"), rep.skipped);
        QJsonArray w;
        for (const QString &msg : rep.warnings) w.append(msg);
        o.insert(QStringLiteral("warnings"), w);
        out() << QJsonDocument(o).toJson(QJsonDocument::Indented);
    } else {
        for (const QString &msg : rep.warnings)
            err() << msg << "\n";
        out() << i18n::tr("import.done", { QString::number(rep.topics),
                                          QString::number(rep.messages),
                                          QString::number(rep.runs),
                                          QString::number(rep.blobs),
                                          QString::number(rep.skipped) }) << "\n";
    }
    return 0;
}

int runPolicyCommand(QStringList args)
{
    if (args.isEmpty()) {
        err() << i18n::tr("cli.usage_hint") << "\n";
        return 1;
    }
    const QString sub = args.takeFirst();
    const bool json = takeFlag(args, QStringLiteral("--json"));
    const QString project = takeOpt(args, QStringLiteral("--project"));
    const QString managed = takeOpt(args, QStringLiteral("--managed-dir"));
    const QString target = takeOpt(args, QStringLiteral("--target"));
    const QString agent = takeOpt(args, QStringLiteral("--agent"));
    const QString session = takeOpt(args, QStringLiteral("--session"));
    const QString action = takeOpt(args, QStringLiteral("--action"));
    const QString effect = takeOpt(args, QStringLiteral("--effect"));
    const QString layer = takeOpt(args, QStringLiteral("--layer"));
    const QString scope = takeOpt(args, QStringLiteral("--scope"));
    const QString id = takeOpt(args, QStringLiteral("--id"));

    policy::PolicyEngine engine;
    if (!managed.isEmpty())
        engine.setManagedDir(managed);
    engine.setProjectRoot(project.isEmpty() ? QDir::currentPath() : project);
    engine.reload();

    if (sub == QLatin1String("check")) {
        const QString act = !action.isEmpty() ? action : (!args.isEmpty() ? args.first() : QString());
        if (act.isEmpty()) { err() << i18n::tr("cli.usage_hint") << "\n"; return 1; }
        QString dErr;
        const QString d = dataDirPath(&dErr);
        if (!d.isEmpty() && QFileInfo::exists(dbPathFor(d))) {
            store::Database ro;
            if (ro.open(dbPathFor(d), true))
                engine.reloadFromDb(ro);
        }
        const auto dec = engine.evaluate(act, target, agent, session);
        if (json) {
            QJsonObject o;
            o.insert(QStringLiteral("effect"), policy::PolicyEngine::effectName(dec.effect));
            o.insert(QStringLiteral("layer"), policy::PolicyEngine::layerName(dec.layer));
            o.insert(QStringLiteral("rule_id"), dec.ruleId);
            o.insert(QStringLiteral("locked"), dec.locked);
            o.insert(QStringLiteral("is_default"), dec.isDefault);
            o.insert(QStringLiteral("reason"), dec.reason);
            out() << QJsonDocument(o).toJson(QJsonDocument::Indented);
        } else {
            out() << policy::PolicyEngine::effectName(dec.effect) << " — " << dec.reason << "\n";
        }
        return dec.effect == policy::Effect::Deny ? 3 : 0;
    }

    if (sub == QLatin1String("rules")) {
        QString dErr;
        const QString d = dataDirPath(&dErr);
        if (!d.isEmpty() && QFileInfo::exists(dbPathFor(d))) {
            store::Database ro;
            if (ro.open(dbPathFor(d), true))
                engine.reloadFromDb(ro);
        }
        QJsonArray arr;
        for (const auto &r : engine.rules()) {
            QJsonObject o;
            o.insert(QStringLiteral("rule_id"), r.ruleId);
            o.insert(QStringLiteral("layer"), policy::PolicyEngine::layerName(r.layer));
            o.insert(QStringLiteral("effect"), policy::PolicyEngine::effectName(r.effect));
            o.insert(QStringLiteral("action"), r.action);
            o.insert(QStringLiteral("target"), r.target);
            o.insert(QStringLiteral("scope"), r.scope);
            arr.append(o);
        }
        if (json) {
            out() << QJsonDocument(arr).toJson(QJsonDocument::Indented);
        } else {
            for (const QJsonValue &v : arr) {
                const QJsonObject o = v.toObject();
                out() << o.value(QStringLiteral("rule_id")).toString() << "\t"
                      << o.value(QStringLiteral("layer")).toString() << "\t"
                      << o.value(QStringLiteral("effect")).toString() << "\t"
                      << o.value(QStringLiteral("action")).toString() << "\t"
                      << o.value(QStringLiteral("target")).toString() << "\n";
            }
        }
        return 0;
    }

    if (sub == QLatin1String("add")) {
        store::StoreWriter writer;
        QString d, e;
        if (!ensureMigratedWriter(writer, &d, &e)) {
            err() << e << "\n";
            return 1;
        }
        policy::PolicyRule r;
        r.ruleId = id;
        r.action = action;
        r.target = target.isEmpty() ? QStringLiteral("*") : target;
        r.layer = policy::PolicyEngine::parseLayer(layer.isEmpty() ? QStringLiteral("project") : layer);
        r.effect = policy::PolicyEngine::parseEffect(effect.isEmpty() ? QStringLiteral("ask") : effect);
        r.scope = scope;
        const bool ok = writer.execWriteSync([&](store::Database &db, QString *errOut) {
            return engine.addRule(r, &db, errOut);
        }, &e);
        if (!ok) {
            err() << e << "\n";
            return 1;
        }
        out() << i18n::tr("policy.rule_added", { r.action }) << "\n";
        return 0;
    }

    if (sub == QLatin1String("remove") && !args.isEmpty()) {
        store::StoreWriter writer;
        QString d, e;
        if (!ensureMigratedWriter(writer, &d, &e)) {
            err() << e << "\n";
            return 1;
        }
        const bool ok = writer.execWriteSync([&](store::Database &db, QString *errOut) {
            return engine.removeRule(args.first(), &db, errOut);
        }, &e);
        if (!ok) {
            err() << e << "\n";
            return 1;
        }
        out() << i18n::tr("policy.rule_removed", { args.first() }) << "\n";
        return 0;
    }

    err() << i18n::tr("cli.usage_hint") << "\n";
    return 1;
}

int runSecretCommand(QStringList args)
{
    if (args.isEmpty()) {
        err() << i18n::tr("cli.usage_hint") << "\n";
        return 1;
    }
    const QString sub = args.takeFirst();
    QString e;
    const QString d = dataDirPath(&e);
    if (d.isEmpty()) {
        err() << e << "\n";
        return 2;
    }
    secrets::SecretVault vault(d);

    if (sub == QLatin1String("backend")) {
        out() << vault.backendName() << "\n";
        return vault.available() ? 0 : 1;
    }
    if (sub == QLatin1String("list")) {
        for (const QString &k : vault.listKeys())
            out() << k << "\n";
        return 0;
    }
    if (sub == QLatin1String("set") && args.size() == 2) {
        if (!vault.put(args[0], args[1], &e)) {
            err() << e << "\n";
            return 1;
        }
        out() << i18n::tr("secret.stored", { args[0], vault.backendName() }) << "\n";
        return 0;
    }
    if (sub == QLatin1String("get") && args.size() == 1) {
        const auto val = vault.get(args[0], &e);
        if (!val) {
            err() << (e.isEmpty() ? i18n::tr("secret.not_found", { args[0] }) : e) << "\n";
            return 1;
        }
        out() << *val << "\n";
        return 0;
    }
    if (sub == QLatin1String("delete") && args.size() == 1) {
        if (!vault.remove(args[0], &e)) {
            err() << e << "\n";
            return 1;
        }
        out() << i18n::tr("secret.deleted", { args[0] }) << "\n";
        return 0;
    }
    if (sub == QLatin1String("migrate") && args.size() == 1) {
        const int n = vault.migrateLegacyJson(args[0], &e);
        if (n < 0) {
            err() << e << "\n";
            return 1;
        }
        out() << i18n::tr("secret.migrated", { QString::number(n), vault.backendName() }) << "\n";
        return 0;
    }

    err() << i18n::tr("cli.usage_hint") << "\n";
    return 1;
}

int runSandboxTestCommand(QStringList args)
{
    const QString binDir = QFileInfo(QCoreApplication::applicationFilePath()).absolutePath();
    QString sbBin = binDir + QStringLiteral("/zabot-sandbox");
    if (!QFileInfo::exists(sbBin))
        sbBin = QStringLiteral("zabot-sandbox");

    QStringList sbArgs{ QStringLiteral("--self-test"),
                        QStringLiteral("--lang"), i18n::Translator::currentCode() };
    sbArgs += args;

    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(sbBin, sbArgs);
    if (!p.waitForFinished(10000)) {
        p.kill();
        err() << i18n::tr("sandbox.self_test_fail") << "\n";
        return 1;
    }
    out() << QString::fromUtf8(p.readAll());
    return p.exitCode();
}

int runScmCommand(QStringList args)
{
    if (args.isEmpty()) {
        err() << i18n::tr("cli.usage_hint") << "\n";
        return 1;
    }
    const QString sub = args.takeFirst();
    const QString repoDir = takeOpt(args, QStringLiteral("--repo"));
    const QString prRef = takeOpt(args, QStringLiteral("--pr"));
    const QString title = takeOpt(args, QStringLiteral("--title"));
    const QString body = takeOpt(args, QStringLiteral("--body"));
    const QString base = takeOpt(args, QStringLiteral("--base"));
    const QString head = takeOpt(args, QStringLiteral("--head"));
    const QString method = takeOpt(args, QStringLiteral("--method"));
    const QString ghBin = takeOpt(args, QStringLiteral("--gh-bin"));
    const QString managed = takeOpt(args, QStringLiteral("--managed-dir"));
    const bool json = takeFlag(args, QStringLiteral("--json"));

    const QString cwd = repoDir.isEmpty() ? QDir::currentPath() : repoDir;
    policy::PolicyEngine pol;
    if (!managed.isEmpty())
        pol.setManagedDir(managed);
    pol.setProjectRoot(cwd);
    pol.reload();
    QString dErr;
    const QString d = dataDirPath(&dErr);
    if (!d.isEmpty() && QFileInfo::exists(dbPathFor(d))) {
        store::Database ro;
        if (ro.open(dbPathFor(d), true))
            pol.reloadFromDb(ro);
    }

    scm::ScmProvider provider;
    if (!ghBin.isEmpty())
        provider.setGhBinary(ghBin);
    provider.setPolicyEngine(&pol);

    QEventLoop loop;
    scm::ScmResult result;
    auto cb = [&](const scm::ScmResult &r) {
        result = r;
        loop.quit();
    };
    if (sub == QLatin1String("pr")) {
        scm::PrCreateRequest req;
        req.repoDir = cwd;
        req.title = title;
        req.body = body;
        req.baseBranch = base;
        req.headBranch = head;
        req.draft = !takeFlag(args, QStringLiteral("--ready"));
        provider.createDraftPr(req, cb);
    } else if (sub == QLatin1String("checks")) {
        provider.listChecks(cwd, prRef, cb);
    } else if (sub == QLatin1String("comments")) {
        provider.listReviewComments(cwd, prRef, cb);
    } else if (sub == QLatin1String("merge")) {
        provider.mergePr(cwd, prRef, method, cb);
    } else {
        err() << i18n::tr("cli.usage_hint") << "\n";
        return 1;
    }
    loop.exec();

    if (!result.ok) {
        err() << result.error << "\n";
        return result.blockedByPolicy ? 3 : 1;
    }
    if (json && !result.jsonArray.isEmpty())
        out() << QJsonDocument(result.jsonArray).toJson(QJsonDocument::Indented);
    else if (json && !result.json.isEmpty())
        out() << QJsonDocument(result.json).toJson(QJsonDocument::Indented);
    else
        out() << result.text << "\n";
    return 0;
}

} // namespace zabot::ctl
