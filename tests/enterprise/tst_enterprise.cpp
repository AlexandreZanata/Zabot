#include <QtTest>

#include "core/acp/AcpTerminalHost.h"
#include "core/audit/AuditLog.h"
#include "core/bus/AgentBus.h"
#include "core/goals/Sandbox.h"
#include "core/hub/HubServer.h"
#include "core/i18n/Translator.h"
#include "core/InProcessCore.h"
#include "core/policy/PolicyEngine.h"
#include "core/pool/AgentPool.h"
#include "core/sandbox/NetProxy.h"
#include "core/scm/ScmProvider.h"
#include "core/secrets/SecretVault.h"
#include "core/store/BlobStore.h"
#include "core/store/Database.h"
#include "core/store/LegacyImporter.h"
#include "core/store/Migrator.h"
#include "core/store/StoreWriter.h"
#include "client/ClientStore.h"
#include "client/SshTunnel.h"
#include "ui/viewmodels/EnterpriseProxies.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sqlite3.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

class EnterpriseTest : public QObject
{
    Q_OBJECT

private slots:
    void translatorParityAndPlaceholders()
    {
        const QStringList keys = zabot::i18n::Translator::allKeys();
        QVERIFY(keys.size() >= 30);
        for (const QString &k : keys) {
            const QString pt = zabot::i18n::Translator::trFor(zabot::i18n::Lang::Pt, k.toUtf8().constData());
            const QString en = zabot::i18n::Translator::trFor(zabot::i18n::Lang::En, k.toUtf8().constData());
            QVERIFY2(!pt.isEmpty() && pt != k, qPrintable(k));
            QVERIFY2(!en.isEmpty() && en != k, qPrintable(k));
        }
        zabot::i18n::Translator::setLanguage(zabot::i18n::Lang::En);
        QVERIFY(zabot::i18n::tr("store.backup_ok", { QStringLiteral("/tmp/a.db") }).contains(QStringLiteral("/tmp/a.db")));
        zabot::i18n::Translator::setLanguage(zabot::i18n::Lang::Pt);
        QVERIFY(zabot::i18n::tr("store.backup_ok", { QStringLiteral("/tmp/a.db") }).contains(QStringLiteral("Backup criado")));
        QVERIFY(!zabot::i18n::Translator::setLanguageCode(QStringLiteral("fr")));
    }

    void redactorAndVaultMigration()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        qputenv("ZABOT_ALLOW_PLAINTEXT_VAULT", "1");

        auto &red = zabot::secrets::Redactor::instance();
        red.clearSecrets();
        red.registerSecret(QStringLiteral("my-super-secret-value-123"));
        const QString redacted = red.redact(QStringLiteral("tok=sk-1234567890abcdefghijklmnop Bearer abcdefghijklmnopqrstuv my-super-secret-value-123"));
        QVERIFY(!redacted.contains(QStringLiteral("sk-1234567890")));
        QVERIFY(!redacted.contains(QStringLiteral("my-super-secret-value-123")));
        QVERIFY(redacted.contains(QStringLiteral("[REDACTED]")));

        const QString legacyJson = tmp.path() + QStringLiteral("/secrets.json");
        {
            QFile f(legacyJson);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(R"({"github_token":"ghp_1234567890abcdefghijklmno","webhook":"wh-secret-999"})");
            f.close();
        }

        zabot::secrets::SecretVault vault(tmp.path(), zabot::secrets::VaultBackend::PlaintextFile);
        QVERIFY(vault.available());
        QString err;
        const int migrated = vault.migrateLegacyJson(legacyJson, &err);
        QCOMPARE(migrated, 2);
        QVERIFY(!QFile::exists(legacyJson));
        QCOMPARE(vault.get(QStringLiteral("github_token")).value_or(QString()), QStringLiteral("ghp_1234567890abcdefghijklmno"));
        QCOMPARE(vault.listKeys().size(), 2);
        QVERIFY(vault.remove(QStringLiteral("webhook")));
        QVERIFY(!vault.get(QStringLiteral("webhook")).has_value());
        qunsetenv("ZABOT_ALLOW_PLAINTEXT_VAULT");
    }

    void databaseFts5AndStoreWriterAtomicity()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString dbPath = tmp.path() + QStringLiteral("/zabot.db");
        const QString backupDir = tmp.path() + QStringLiteral("/backups");

        zabot::store::StoreWriter writer;
        QString err;
        QVERIFY2(writer.open(dbPath, backupDir, &err), qPrintable(err));

        QSignalSpy committedSpy(&writer, &zabot::store::StoreWriter::eventCommitted);
        zabot::store::EventInput ev;
        ev.type = QStringLiteral("test.created");
        ev.streamId = QStringLiteral("run-1");
        ev.payload.insert(QStringLiteral("secret"), QStringLiteral("sk-abcdef1234567890abcdef"));
        ev.projection = [](zabot::store::Database &db, const zabot::store::EventRecord &rec, QString *e) {
            zabot::store::Statement ins(db, "INSERT INTO me_fts(kind, scope_id, title, body) VALUES('note', ?1, 'Hello', ?2);", e);
            if (!ins.valid()) return false;
            ins.bindText(1, rec.streamId);
            ins.bindText(2, QStringLiteral("transactional fulltext search payload"));
            return ins.step() == SQLITE_DONE;
        };

        zabot::store::EventRecord rec;
        QVERIFY2(writer.appendEventSync(std::move(ev), &rec, &err), qPrintable(err));
        QCOMPARE(rec.seq, 1LL);
        QVERIFY(!rec.payloadJson.contains(QStringLiteral("sk-abcdef1234567890")));
        QTRY_VERIFY(!committedSpy.isEmpty());

        // Outbox & FTS5 query check.
        zabot::store::Database ro;
        QVERIFY(ro.open(dbPath, true));
        {
            zabot::store::Statement st(ro, "SELECT COUNT(*) FROM ev_outbox WHERE seq = 1;");
            QVERIFY(st.valid() && st.step() == SQLITE_ROW);
            QCOMPARE(st.colInt64(0), 1LL);
        }
        {
            zabot::store::Statement fts(ro, "SELECT scope_id FROM me_fts WHERE me_fts MATCH 'transactional';");
            QVERIFY(fts.valid() && fts.step() == SQLITE_ROW);
            QCOMPARE(fts.colText(0), QStringLiteral("run-1"));
        }

        // JSONL journal import idempotency.
        const QString jsonl = tmp.path() + QStringLiteral("/journal.jsonl");
        {
            QFile f(jsonl);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("{\"type\":\"goals.iter\",\"iter\":1}\n{\"type\":\"goals.iter\",\"iter\":2}\n");
            f.close();
        }
        QCOMPARE(writer.importJournalJsonl(jsonl, QStringLiteral("goal-1")), 2);
        QCOMPARE(writer.importJournalJsonl(jsonl, QStringLiteral("goal-1")), 0);
        writer.close();
    }

    void legacyImporterReadOnlyAndBlobGc()
    {
        QTemporaryDir legacy;
        QTemporaryDir dest;
        QVERIFY(legacy.isValid() && dest.isValid());

        // Build legacy DB & flat blob.
        const QString legacyDbPath = legacy.path() + QStringLiteral("/zabot.db");
        {
            zabot::store::Database db;
            QVERIFY(db.open(legacyDbPath, false));
            QVERIFY(zabot::store::Migrator::migrate(db, QString()));
            QVERIFY(db.exec(QStringLiteral("INSERT INTO bt_topics(topic_id, bot_id, title, updated_at_ms) VALUES('t1','b1','Old Topic',100);")));
            QVERIFY(db.exec(QStringLiteral("INSERT INTO bt_chat(message_id, topic_id, role, text, created_at_ms) VALUES('m1','t1','user','tok sk-1234567890abcdefghij',101);")));
            db.close();
        }
        QDir().mkpath(legacy.path() + QStringLiteral("/blobs"));
        {
            QFile bf(legacy.path() + QStringLiteral("/blobs/sample.bin"));
            QVERIFY(bf.open(QIODevice::WriteOnly));
            bf.write("legacy-blob-data");
            bf.close();
        }

        // Make legacy directory read-only to prove INV-12 compliance.
        ::chmod(legacyDbPath.toLocal8Bit().constData(), 0444);
        ::chmod(legacy.path().toLocal8Bit().constData(), 0555);

        zabot::store::StoreWriter writer;
        QVERIFY(writer.open(dest.path() + QStringLiteral("/zabot.db"), dest.path() + QStringLiteral("/backups")));
        const auto rep1 = zabot::store::LegacyImporter::importFrom(legacy.path(), writer, dest.path());
        const auto rep2 = zabot::store::LegacyImporter::importFrom(legacy.path(), writer, dest.path());

        // Restore permissions so QTemporaryDir cleans up cleanly.
        ::chmod(legacy.path().toLocal8Bit().constData(), 0755);
        ::chmod(legacyDbPath.toLocal8Bit().constData(), 0644);

        QVERIFY2(rep1.ok, qPrintable(rep1.error));
        QCOMPARE(rep1.topics, 1);
        QCOMPARE(rep1.messages, 1);
        QCOMPARE(rep1.blobs, 1);
        QCOMPARE(rep2.topics, 0);
        QCOMPARE(rep2.messages, 0);
        QCOMPARE(rep2.skipped, 2);

        // Verify unreferenced blob GC.
        zabot::store::BlobStore blobs(dest.path());
        QString shaUnref;
        writer.execWriteSync([&](zabot::store::Database &db, QString *) {
            shaUnref = blobs.put("orphan-data", &db);
            return !shaUnref.isEmpty();
        });
        QVERIFY(blobs.exists(shaUnref));
        int removed = 0;
        writer.execWriteSync([&](zabot::store::Database &db, QString *) {
            removed = blobs.garbageCollect(db, 0);
            return true;
        });
        QCOMPARE(removed, 1);
        QVERIFY(!blobs.exists(shaUnref));
        writer.close();
    }

    void auditHashChainTamperPurgeAndExport()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString dbPath = tmp.path() + QStringLiteral("/zabot.db");

        zabot::store::StoreWriter writer;
        QVERIFY(writer.open(dbPath, tmp.path() + QStringLiteral("/backups")));
        for (int i = 0; i < 3; ++i) {
            zabot::store::EventInput ev;
            ev.type = QStringLiteral("audit.test");
            ev.streamId = QStringLiteral("s1");
            ev.payload.insert(QStringLiteral("n"), i);
            ev.recordedAtMs = 1000 + i;
            QVERIFY(writer.appendEventSync(std::move(ev)));
        }

        // Insert old snapshot and metric for purge check.
        QVERIFY(writer.execWriteSync([](zabot::store::Database &db, QString *) {
            return db.exec(QStringLiteral("INSERT INTO ex_snapshots(session_id, partial_text, recorded_at_ms) VALUES('s1','old',1000);")) &&
                   db.exec(QStringLiteral("INSERT INTO te_turn_metrics(session_id, agent_id, duration_ms, recorded_at_ms) VALUES('s1','a1',50,1000);"));
        }));

        // Verify valid chain + exports.
        {
            zabot::store::Database ro;
            QVERIFY(ro.open(dbPath, true));
            const auto vr = zabot::audit::AuditLog::verifyChain(ro);
            QVERIFY2(vr.ok, qPrintable(vr.message));
            QCOMPARE(vr.checkedCount, 3LL);

            int cnt = 0;
            const QString jOut = tmp.path() + QStringLiteral("/audit.jsonl");
            QVERIFY(zabot::audit::AuditLog::exportJsonl(ro, jOut, 0, &cnt));
            QCOMPARE(cnt, 3);
            const QString oOut = tmp.path() + QStringLiteral("/audit.otlp.json");
            QVERIFY(zabot::audit::AuditLog::exportOtlpJson(ro, oOut, 0, &cnt));
            QCOMPARE(cnt, 3);
            QFile of(oOut);
            QVERIFY(of.open(QIODevice::ReadOnly));
            QVERIFY(QJsonDocument::fromJson(of.readAll()).object().contains(QStringLiteral("resourceLogs")));
        }

        // Purge expired events with anchor and verify remaining chain still validates.
        zabot::store::BlobStore blobs(tmp.path());
        zabot::audit::PurgeResult pr;
        QVERIFY(writer.execWriteSync([&](zabot::store::Database &db, QString *) {
            pr = zabot::audit::AuditLog::purgeOlderThanDays(db, blobs, 1, true);
            return pr.ok;
        }));
        QCOMPARE(pr.snapshotsDeleted, 1);
        QCOMPARE(pr.metricsDeleted, 1);
        QCOMPARE(pr.eventsDeleted, 3);

        // Append new event post-anchor and verify chain resumes cleanly from anchor.
        zabot::store::EventInput post;
        post.type = QStringLiteral("audit.post_purge");
        post.streamId = QStringLiteral("s1");
        QVERIFY(writer.appendEventSync(std::move(post)));
        {
            zabot::store::Database ro;
            QVERIFY(ro.open(dbPath, true));
            const auto vr = zabot::audit::AuditLog::verifyChain(ro);
            QVERIFY2(vr.ok, qPrintable(vr.message));
            QCOMPARE(vr.checkedCount, 1LL);
        }

        // Tamper payload directly and verify detection catches exact broken seq.
        QVERIFY(writer.execWriteSync([](zabot::store::Database &db, QString *) {
            return db.exec(QStringLiteral("UPDATE ev_events SET payload_json = '{\"tampered\":true}' WHERE seq = 4;"));
        }));
        {
            zabot::store::Database ro;
            QVERIFY(ro.open(dbPath, true));
            const auto vr = zabot::audit::AuditLog::verifyChain(ro);
            QVERIFY(!vr.ok);
            QCOMPARE(vr.brokenSeq, 4LL);
        }
        writer.close();
    }

    void policyPrecedenceLocksApprovalsAndToolPinning()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString managedDir = tmp.path() + QStringLiteral("/managed");
        const QString projDir = tmp.path() + QStringLiteral("/proj");
        QDir().mkpath(managedDir);
        QDir().mkpath(projDir + QStringLiteral("/.zabot"));

        {
            QFile f(managedDir + QStringLiteral("/00-org.toml"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("[locks]\n\"net.connect\" = \"deny\"\n\n"
                    "[[rule]]\nid = \"m1\"\naction = \"exec\"\ntarget = \"rm -rf*\"\neffect = \"deny\"\n");
            f.close();
        }
        {
            QFile f(projDir + QStringLiteral("/.zabot/policy.toml"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("[[rule]]\nid = \"p-allow\"\naction = \"net.connect\"\ntarget = \"*\"\neffect = \"allow\"\n"
                    "[[rule]]\nid = \"p-exec-allow\"\naction = \"exec\"\ntarget = \"echo*\"\neffect = \"allow\"\n"
                    "[[rule]]\nid = \"p-exec-deny\"\naction = \"exec\"\ntarget = \"echo secret*\"\neffect = \"deny\"\n");
            f.close();
        }

        zabot::store::Database db;
        QVERIFY(db.open(tmp.path() + QStringLiteral("/zabot.db"), false));
        QVERIFY(zabot::store::Migrator::migrate(db, QString()));

        zabot::policy::PolicyEngine engine;
        engine.setManagedDir(managedDir);
        engine.setProjectRoot(projDir);
        QVERIFY(engine.reload());

        // Managed lock beats project allow.
        QCOMPARE(engine.evaluate(QStringLiteral("net.connect"), QStringLiteral("example.com")).effect,
                 zabot::policy::Effect::Deny);
        // Deny beats allow within same layer.
        QCOMPARE(engine.evaluate(QStringLiteral("exec"), QStringLiteral("echo secret 1")).effect,
                 zabot::policy::Effect::Deny);
        // Default safety gate for git.push and pr.merge.
        QCOMPARE(engine.evaluate(QStringLiteral("git.push"), QStringLiteral("origin/main")).effect,
                 zabot::policy::Effect::Ask);
        QCOMPARE(engine.evaluate(QStringLiteral("pr.merge"), QStringLiteral("42")).effect,
                 zabot::policy::Effect::Ask);

        // Runtime removal of managed rule fails.
        QString err;
        QVERIFY(!engine.removeRule(QStringLiteral("m1"), &db, &err));

        // Adding lower-layer rule overriding locked action fails.
        zabot::policy::PolicyRule overrideRule;
        overrideRule.layer = zabot::policy::Layer::Project;
        overrideRule.action = QStringLiteral("net.connect");
        overrideRule.effect = zabot::policy::Effect::Allow;
        QVERIFY(!engine.addRule(overrideRule, &db, &err));

        // Approval `allow_always` persists a project rule.
        QVERIFY(engine.recordApproval(db, QStringLiteral("t1"), QStringLiteral("git.push"),
                                      QStringLiteral("origin/feat"), QStringLiteral("allow_always"),
                                      QStringLiteral("user"), projDir));
        QCOMPARE(engine.evaluate(QStringLiteral("git.push"), QStringLiteral("origin/feat")).effect,
                 zabot::policy::Effect::Allow);

        // MCP tool hash pinning detects schema drift.
        QCOMPARE(engine.verifyOrPinTool(db, QStringLiteral("srv"), QStringLiteral("read"), R"({"a":1})", false),
                 zabot::policy::ToolPinStatus::Unpinned);
        QCOMPARE(engine.verifyOrPinTool(db, QStringLiteral("srv"), QStringLiteral("read"), R"({"a":1})", true),
                 zabot::policy::ToolPinStatus::Pinned);
        QCOMPARE(engine.verifyOrPinTool(db, QStringLiteral("srv"), QStringLiteral("read"), R"({"a":1})", false),
                 zabot::policy::ToolPinStatus::Match);
        QCOMPARE(engine.verifyOrPinTool(db, QStringLiteral("srv"), QStringLiteral("read"), R"({"a":2})", false),
                 zabot::policy::ToolPinStatus::Changed);
    }

    void netProxyFailClosedAllowlist()
    {
        zabot::sandbox::NetProxy proxy;
        QVERIFY(!proxy.isHostAllowed(QStringLiteral("example.com")));
        proxy.setAllowHosts({ QStringLiteral("api.allowed.test"), QStringLiteral("*.sub.test") });
        QVERIFY(proxy.isHostAllowed(QStringLiteral("api.allowed.test")));
        QVERIFY(proxy.isHostAllowed(QStringLiteral("a.sub.test")));
        QVERIFY(!proxy.isHostAllowed(QStringLiteral("evil.test")));

        QVERIFY(proxy.start(0));
        QSignalSpy deniedSpy(&proxy, &zabot::sandbox::NetProxy::requestDenied);

        const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        QVERIFY(fd >= 0);
        struct sockaddr_in addr {};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(proxy.port());
        QCOMPARE(::connect(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)), 0);
        const char *req = "CONNECT evil.test:443 HTTP/1.1\r\nHost: evil.test:443\r\n\r\n";
        QVERIFY(::send(fd, req, strlen(req), 0) > 0);

        QByteArray resp;
        QElapsedTimer et;
        et.start();
        while (et.elapsed() < 2000 && !resp.contains("403")) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            char buf[512];
            const ssize_t n = ::recv(fd, buf, sizeof(buf), MSG_DONTWAIT);
            if (n > 0) resp.append(buf, int(n));
        }
        ::close(fd);
        QVERIFY(resp.contains("403 Forbidden"));
        QVERIFY(!deniedSpy.isEmpty());
        proxy.stop();
    }

    void acpTerminalHostMediationAndBounds()
    {
        zabot::policy::PolicyEngine policy;
        zabot::policy::PolicyRule denyRule;
        denyRule.layer = zabot::policy::Layer::Project;
        denyRule.effect = zabot::policy::Effect::Deny;
        denyRule.action = QStringLiteral("exec");
        denyRule.target = QStringLiteral("forbidden*");
        QVERIFY(policy.addRule(denyRule));

        zabot::acp::AcpTerminalHost host;
        host.setPolicyEngine(&policy);

        bool deniedCalled = false;
        host.handleRequest(QStringLiteral("terminal/create"),
                           QJsonObject{ { QStringLiteral("command"), QStringLiteral("forbidden-cmd") } },
                           [&](bool ok, const QJsonObject &, const QString &err) {
            deniedCalled = !ok && !err.isEmpty();
        });
        QVERIFY(deniedCalled);

        QString termId;
        host.handleRequest(QStringLiteral("terminal/create"),
                           QJsonObject{ { QStringLiteral("command"), QStringLiteral("/bin/echo") },
                                        { QStringLiteral("args"), QJsonArray{ QStringLiteral("sk-1234567890abcdefghijklmnop") } } },
                           [&](bool ok, const QJsonObject &res, const QString &) {
            QVERIFY(ok);
            termId = res.value(QStringLiteral("terminalId")).toString();
        });
        QVERIFY(!termId.isEmpty());

        bool waited = false;
        host.handleRequest(QStringLiteral("terminal/wait_for_exit"),
                           QJsonObject{ { QStringLiteral("terminalId"), termId } },
                           [&](bool ok, const QJsonObject &res, const QString &) {
            QVERIFY(ok);
            QCOMPARE(res.value(QStringLiteral("exitCode")).toInt(-1), 0);
            waited = true;
        });
        QTRY_VERIFY(waited);

        QString output;
        host.handleRequest(QStringLiteral("terminal/output"),
                           QJsonObject{ { QStringLiteral("terminalId"), termId } },
                           [&](bool ok, const QJsonObject &res, const QString &) {
            QVERIFY(ok);
            output = res.value(QStringLiteral("output")).toString();
        });
        QVERIFY(!output.contains(QStringLiteral("sk-1234567890")));
        QVERIFY(output.contains(QStringLiteral("[REDACTED]")));

        host.handleRequest(QStringLiteral("terminal/release"), QJsonObject{ { QStringLiteral("terminalId"), termId } }, nullptr);
    }

    void boundedAgentBusAndClientStore()
    {
        zabot::bus::AgentBus bus;
        for (int i = 0; i < 2500; ++i) {
            zabot::bus::Envelope e;
            e.id = QStringLiteral("msg-%1").arg(i);
            e.from = QStringLiteral("a");
            e.to = QStringLiteral("b");
            e.body = QStringLiteral("hi");
            bus.send(e);
        }
        // Oldest IDs evicted after cap (2000), latest ID still deduplicated.
        zabot::bus::Envelope dup;
        dup.id = QStringLiteral("msg-2499");
        dup.from = QStringLiteral("a");
        dup.to = QStringLiteral("b");
        dup.body = QStringLiteral("hi");
        QVERIFY(bus.send(dup).deduplicated);

        zabot::client::ClientStore store(100, 50);
        for (qint64 seq = 1; seq <= 10000; ++seq) {
            QJsonObject ev;
            ev.insert(QStringLiteral("seq"), seq);
            ev.insert(QStringLiteral("type"), QStringLiteral("tick"));
            ev.insert(QStringLiteral("payload"), QJsonObject{ { QStringLiteral("i"), seq } });
            QVERIFY(store.applyEvent(ev));
        }
        QCOMPARE(store.bufferedEventCount(), 100);
        QCOMPARE(store.lastSeq(), 10000LL);
        QCOMPARE(store.totalEventsSeen(), 10000LL);
        QVERIFY(store.estimatedBytes() < 64 * 1024);

        // Stale event ignored after reconnect.
        QJsonObject stale{ { QStringLiteral("seq"), 9999 }, { QStringLiteral("type"), QStringLiteral("tick") } };
        QVERIFY(!store.applyEvent(stale));
    }

    void hubServerPolicyPinningAndApprovalHooks()
    {
        zabot::hub::HubServer hub;
        bool handlerCalled = false;
        hub.setHandler([&](const zabot::hub::Principal &, const QString &, const QJsonObject &, zabot::hub::ToolReply reply) {
            handlerCalled = true;
            reply(true, QStringLiteral("ok"), {});
        });
        const auto p = hub.createPrincipal(QStringLiteral("p1"), QString(), QStringLiteral("orchestrator"), 0);

        QSignalSpy deniedSpy(&hub, &zabot::hub::HubServer::policyDenied);
        QSignalSpy pinSpy(&hub, &zabot::hub::HubServer::toolPinViolation);

        // Policy Deny blocks dispatch.
        hub.setPolicyHook([](const zabot::hub::Principal &, const QString &, const QJsonObject &, QString *reason) {
            if (reason) *reason = QStringLiteral("blocked");
            return zabot::hub::PolicyAction::Deny;
        });
        bool resOk = true;
        hub.dispatch(p, QStringLiteral("task_status"), QJsonObject{ { QStringLiteral("task_ids"), QJsonArray() } },
                     [&](bool ok, const QString &, const QJsonObject &) { resOk = ok; });
        QVERIFY(!resOk);
        QVERIFY(!handlerCalled);
        QCOMPARE(deniedSpy.count(), 1);

        // Policy Ask without approval hook fails closed.
        hub.setPolicyHook([](const zabot::hub::Principal &, const QString &, const QJsonObject &, QString *) {
            return zabot::hub::PolicyAction::Ask;
        });
        resOk = true;
        hub.dispatch(p, QStringLiteral("task_status"), QJsonObject{ { QStringLiteral("task_ids"), QJsonArray() } },
                     [&](bool ok, const QString &, const QJsonObject &) { resOk = ok; });
        QVERIFY(!resOk);
        QVERIFY(!handlerCalled);

        // Policy Ask with approving hook proceeds.
        hub.setApprovalHook([](const zabot::hub::Principal &, const QString &, const QJsonObject &,
                               const QString &, std::function<void(bool)> done) { done(true); });
        hub.dispatch(p, QStringLiteral("task_status"), QJsonObject{ { QStringLiteral("task_ids"), QJsonArray() } },
                     [&](bool ok, const QString &, const QJsonObject &) { resOk = ok; });
        QVERIFY(resOk);
        QVERIFY(handlerCalled);

        // Tool schema pin violation blocks before handler.
        handlerCalled = false;
        hub.setToolPinHook([](const QString &, const QString &, const QString &, QString *reason) {
            if (reason) *reason = QStringLiteral("hash mismatch");
            return false;
        });
        resOk = true;
        hub.dispatch(p, QStringLiteral("task_status"), QJsonObject{ { QStringLiteral("task_ids"), QJsonArray() } },
                     [&](bool ok, const QString &, const QJsonObject &) { resOk = ok; });
        QVERIFY(!resOk);
        QVERIFY(!handlerCalled);
        QCOMPARE(pinSpy.count(), 1);
    }

    void sandboxDefaultsAndFailClosedNetns()
    {
        zabot::goals::SandboxPolicy pol;
        QVERIFY(pol.useZabotSandbox);
        pol.enabled = true;
        pol.network = true;
        pol.failClosedNetwork = true;
        QString prog = QStringLiteral("/bin/true");
        QStringList args;
        zabot::goals::sandbox::wrap(pol, QProcessEnvironment::systemEnvironment(), &prog, &args);
        if (zabot::goals::sandbox::available()) {
            if (!zabot::goals::sandbox::netnsRelayAvailable())
                QVERIFY(args.contains(QStringLiteral("--unshare-net")));
            const QString sb = zabot::goals::sandbox::zabotSandboxPath();
            if (!sb.isEmpty())
                QVERIFY(args.contains(sb));
        }
    }

    void agentPoolColdStartRetryRecovers()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString marker = tmp.path() + QStringLiteral("/attempt.txt");
        const QString script = tmp.path() + QStringLiteral("/flaky_acp.py");
        {
            QFile f(script);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(
                "import json, os, sys\n"
                "marker = sys.argv[1]\n"
                "if not os.path.exists(marker):\n"
                "    open(marker, 'w').write('1')\n"
                "    sys.stderr.write('init timeout transient\\n')\n"
                "    sys.exit(1)\n"
                "for line in sys.stdin:\n"
                "    msg = json.loads(line)\n"
                "    mid = msg.get('id')\n"
                "    meth = msg.get('method')\n"
                "    if meth == 'initialize':\n"
                "        sys.stdout.write(json.dumps({'jsonrpc':'2.0','id':mid,'result':{'protocolVersion':1,'agentCapabilities':{}}})+'\\n')\n"
                "    elif meth == 'session/new':\n"
                "        sys.stdout.write(json.dumps({'jsonrpc':'2.0','id':mid,'result':{'sessionId':'s1','configOptions':[]}})+'\\n')\n"
                "    elif meth == 'session/prompt':\n"
                "        sys.stdout.write(json.dumps({'jsonrpc':'2.0','method':'session/update','params':{'sessionId':'s1','update':{'sessionUpdate':'agent_message_chunk','content':{'type':'text','text':'recovered'}}}})+'\\n')\n"
                "        sys.stdout.write(json.dumps({'jsonrpc':'2.0','id':mid,'result':{'stopReason':'end_turn'}})+'\\n')\n"
                "    sys.stdout.flush()\n");
            f.close();
        }
        zabot::pool::AgentPool pool;
        pool.setInitRetryCount(1);
        pool.setInitRetryBackoffMs(50);
        QSignalSpy retrySpy(&pool, &zabot::pool::AgentPool::initRetried);

        zabot::pool::SessionConfig sc;
        sc.key = QStringLiteral("k1");
        sc.profile.id = QStringLiteral("flaky");
        sc.profile.agent = QStringLiteral("custom");
        sc.profile.command = QStringLiteral("python3");
        sc.profile.args = { script, marker };
        sc.cwd = tmp.path();
        sc.sandbox.enabled = false;

        bool done = false;
        zabot::pool::TurnResult result;
        pool.runTurn(sc, QStringLiteral("hi"), 10000, 0, [&](const zabot::pool::TurnResult &r) {
            result = r;
            done = true;
        });
        QTRY_VERIFY_WITH_TIMEOUT(done, 10000);
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.initAttempts, 2);
        QCOMPARE(result.text, QStringLiteral("recovered"));
        QCOMPARE(retrySpy.count(), 1);
    }

    void scmProviderMockGhAndPolicyGate()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString fakeGh = tmp.path() + QStringLiteral("/fake_gh.sh");
        {
            QFile f(fakeGh);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(
                "#!/bin/sh\n"
                "if [ \"$1\" = \"pr\" ] && [ \"$2\" = \"checks\" ]; then\n"
                "  echo '[{\"name\":\"ci\",\"state\":\"SUCCESS\",\"bucket\":\"pass\",\"link\":\"\"}]'\n"
                "  exit 0\n"
                "fi\n"
                "if [ \"$1\" = \"pr\" ] && [ \"$2\" = \"view\" ]; then\n"
                "  echo '{\"reviews\":[],\"comments\":[{\"body\":\"LGTM\"}]}'\n"
                "  exit 0\n"
                "fi\n"
                "echo 'https://example.invalid/pr/99'\n");
            f.close();
            QFile::setPermissions(fakeGh, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        }
        zabot::policy::PolicyEngine pol;
        zabot::scm::ScmProvider scm;
        scm.setGhBinary(fakeGh);
        scm.setPolicyEngine(&pol);

        // Default policy blocks pr.merge (Ask) and git.push (Ask).
        bool done = false;
        zabot::scm::ScmResult res;
        scm.mergePr(tmp.path(), QStringLiteral("99"), QStringLiteral("squash"), [&](const zabot::scm::ScmResult &r) {
            res = r; done = true;
        });
        QTRY_VERIFY(done);
        QVERIFY(!res.ok);
        QVERIFY(res.blockedByPolicy);

        // Checks and review comments work asynchronously.
        done = false;
        scm.listChecks(tmp.path(), QStringLiteral("99"), [&](const zabot::scm::ScmResult &r) {
            res = r; done = true;
        });
        QTRY_VERIFY(done);
        QVERIFY(res.ok);
        QCOMPARE(res.jsonArray.size(), 1);

        // Explicitly allowing git.push permits draft PR creation.
        zabot::policy::PolicyRule allowPush;
        allowPush.layer = zabot::policy::Layer::Project;
        allowPush.effect = zabot::policy::Effect::Allow;
        allowPush.action = QStringLiteral("git.push");
        allowPush.target = QStringLiteral("*");
        QVERIFY(pol.addRule(allowPush));

        done = false;
        zabot::scm::PrCreateRequest pr;
        pr.repoDir = tmp.path();
        pr.title = QStringLiteral("Draft");
        pr.headBranch = QStringLiteral("feat/x");
        scm.createDraftPr(pr, [&](const zabot::scm::ScmResult &r) {
            res = r; done = true;
        });
        QTRY_VERIFY(done);
        QVERIFY(res.ok);
        QVERIFY(res.text.contains(QStringLiteral("/pr/99")));
    }

    void sshTunnelArgsAndMockLifecycle()
    {
        const QStringList args = zabot::client::SshTunnel::buildArgs(
            QStringLiteral("dev@host"), QStringLiteral("/run/user/1000/zabot-orq/core.sock"),
            QStringLiteral("/tmp/local.sock"));
        QVERIFY(args.contains(QStringLiteral("BatchMode=yes")));
        QVERIFY(args.contains(QStringLiteral("ExitOnForwardFailure=yes")));
        QVERIFY(args.contains(QStringLiteral("/tmp/local.sock:/run/user/1000/zabot-orq/core.sock")));

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString fakeSsh = tmp.path() + QStringLiteral("/fake_ssh.sh");
        const QString localSock = tmp.path() + QStringLiteral("/fwd.sock");
        {
            QFile f(fakeSsh);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("#!/bin/sh\ntouch \"$1\"\nsleep 10\n");
            f.close();
        }
        // Use a small python mock that parses -L local:remote and creates local file.
        const QString pySsh = tmp.path() + QStringLiteral("/fake_ssh.py");
        {
            QFile f(pySsh);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("#!/usr/bin/env python3\nimport sys, time\n"
                    "for i, a in enumerate(sys.argv):\n"
                    "    if a == '-L' and i + 1 < len(sys.argv):\n"
                    "        open(sys.argv[i+1].split(':',1)[0], 'w').close()\n"
                    "time.sleep(10)\n");
            f.close();
            QFile::setPermissions(pySsh, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        }
        zabot::client::SshTunnel tunnel;
        tunnel.setSshBinary(pySsh);
        QSignalSpy readySpy(&tunnel, &zabot::client::SshTunnel::ready);
        QString err;
        QVERIFY2(tunnel.start(QStringLiteral("u@h"), QStringLiteral("/r.sock"), localSock, &err), qPrintable(err));
        QTRY_VERIFY_WITH_TIMEOUT(!readySpy.isEmpty(), 3000);
        tunnel.stop();
        QVERIFY(!tunnel.isRunning());
    }

    void enterpriseProxiesBindToInProcessCore()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        zabot::core::InProcessCore core;
        QString err;
        QVERIFY2(core.init(tmp.path(), tmp.path(), QString(), &err), qPrintable(err));

        zabot::ui::AutoRouterProxy autoProxy;
        autoProxy.setCoreApi(&core);
        QSignalSpy modelsSpy(&autoProxy, &zabot::ui::AutoRouterProxy::modelsChanged);
        QSignalSpy savingsSpy(&autoProxy, &zabot::ui::AutoRouterProxy::savingsChanged);
        autoProxy.refreshCatalog();
        autoProxy.refreshSavings();
        autoProxy.pushQuotaWindow(QStringLiteral("opencode-go"), 25.0, 40.0);
        QTRY_VERIFY(!modelsSpy.isEmpty());
        QTRY_VERIFY(!savingsSpy.isEmpty());
        QVERIFY(!autoProxy.models().isEmpty());

        zabot::ui::TasksProxy tasksProxy;
        tasksProxy.setCoreApi(&core);
        QSignalSpy runsSpy(&tasksProxy, &zabot::ui::TasksProxy::runsChanged);
        tasksProxy.refresh();
        QTRY_VERIFY(!runsSpy.isEmpty());

        zabot::ui::ChangesProxy changesProxy;
        changesProxy.setCoreApi(&core);
        QSignalSpy undoSpy(&changesProxy, &zabot::ui::ChangesProxy::undoRequested);
        changesProxy.requestUndoCheckpoint(QStringLiteral("cp-1"));
        QCOMPARE(undoSpy.count(), 1);
        core.shutdown();
    }
};

QTEST_MAIN(EnterpriseTest)
#include "tst_enterprise.moc"
