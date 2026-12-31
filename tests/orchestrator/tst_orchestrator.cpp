#include "core/accounts/AgentLaunch.h"
#include "core/bus/AgentBus.h"
#include "core/goals/GoalControl.h"
#include "core/goals/ProcessTask.h"
#include "core/hub/HubServer.h"
#include "core/orchestrator/OrchestratorConfig.h"
#include "core/orchestrator/OrchestratorStore.h"
#include "core/orchestrator/TaskGraph.h"
#include "core/router/AgentRouter.h"
#include "core/workspace/WorkspaceManager.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace zabot;

namespace {

int gitSync(const QString &cwd, const QStringList &args)
{
    QProcess p;
    p.setWorkingDirectory(cwd);
    p.start(QStringLiteral("git"), args);
    p.waitForFinished(30000);
    return p.exitCode();
}

QString gitOut(const QString &cwd, const QStringList &args)
{
    QProcess p;
    p.setWorkingDirectory(cwd);
    p.start(QStringLiteral("git"), args);
    p.waitForFinished(30000);
    return QString::fromUtf8(p.readAllStandardOutput()).trimmed();
}

} // namespace

class TestOrchestrator : public QObject
{
    Q_OBJECT
private slots:
    void taskGraphIdempotencyCycleAndDepth()
    {
        orchestrator::TaskGraph g;
        orchestrator::TaskRecord t1;
        t1.title = QStringLiteral("Implementar A");
        t1.prompt = QStringLiteral("Criar a.txt");
        t1.idempotencyKey = QStringLiteral("key-task-a-1");
        t1.priority = 1;
        const auto r1 = g.addTask(t1);
        QVERIFY(r1.ok);
        QVERIFY(!r1.deduplicated);

        // Repeat with same idempotency_key must deduplicate.
        const auto r1dup = g.addTask(t1);
        QVERIFY(r1dup.ok);
        QVERIFY(r1dup.deduplicated);
        QCOMPARE(r1dup.taskId, r1.taskId);

        // Depth > 3 rejected.
        orchestrator::TaskRecord tooDeep;
        tooDeep.title = QStringLiteral("Deep");
        tooDeep.prompt = QStringLiteral("x");
        tooDeep.idempotencyKey = QStringLiteral("key-deep-01");
        tooDeep.depth = 4;
        QVERIFY(!g.addTask(tooDeep).ok);

        // Invalid workspace mode rejected (only new/inherit/readonly are allowed).
        orchestrator::TaskRecord badWs;
        badWs.title = QStringLiteral("BadWs");
        badWs.prompt = QStringLiteral("x");
        badWs.idempotencyKey = QStringLiteral("key-badws-1");
        badWs.workspaceMode = QStringLiteral("bogus");
        QVERIFY(!g.addTask(badWs).ok);

        // Missing dependency rejected.
        orchestrator::TaskRecord badDep;
        badDep.title = QStringLiteral("BadDep");
        badDep.prompt = QStringLiteral("x");
        badDep.idempotencyKey = QStringLiteral("key-baddep-1");
        badDep.dependsOn = { QStringLiteral("does-not-exist") };
        QVERIFY(!g.addTask(badDep).ok);

        // Dependent task + priority ordering + cascade cancel.
        orchestrator::TaskRecord t2;
        t2.title = QStringLiteral("Revisar A");
        t2.prompt = QStringLiteral("Revisar a.txt");
        t2.role = QStringLiteral("review");
        t2.idempotencyKey = QStringLiteral("key-task-b-1");
        t2.dependsOn = { r1.taskId };
        const auto r2 = g.addTask(t2);
        QVERIFY(r2.ok);
        QCOMPARE(g.readyTasks().size(), 1);
        QCOMPARE(g.readyTasks().first().taskId, r1.taskId);

        const QStringList cancelled = g.cancelTask(r1.taskId, QStringLiteral("teste"), true);
        QCOMPARE(cancelled.size(), 2);
        QVERIFY(g.allTerminal());
    }

    void processTaskCancelWhileStartingKillsImmediately()
    {
        bool done = false;
        goals::ProcessResult res;
        goals::ProcessTask::Options o;
        o.program = QStringLiteral("/bin/sh");
        o.args = { QStringLiteral("-c"), QStringLiteral("sleep 30") };
        o.cwd = QDir::tempPath();
        goals::ProcessTask *task = goals::ProcessTask::start(this, o, [&](const goals::ProcessResult &r) {
            res = r;
            done = true;
        });
        QVERIFY(task != nullptr);
        task->cancel();
        QTRY_VERIFY_WITH_TIMEOUT(done, 2000);
        QVERIFY(res.cancelled);
    }

    void taskGraphTrimsIdempotencyKey()
    {
        orchestrator::TaskGraph g;
        orchestrator::TaskRecord t;
        t.title = QStringLiteral("Trim");
        t.prompt = QStringLiteral("x");
        t.idempotencyKey = QStringLiteral("  key-trim-1  ");
        const auto r = g.addTask(t);
        QVERIFY(r.ok);
        QCOMPARE(g.find(r.taskId)->idempotencyKey, QStringLiteral("key-trim-1"));
        orchestrator::TaskRecord dup;
        dup.title = QStringLiteral("Trim dup");
        dup.prompt = QStringLiteral("x");
        dup.idempotencyKey = QStringLiteral("key-trim-1");
        const auto r2 = g.addTask(dup);
        QVERIFY(r2.ok);
        QVERIFY(r2.deduplicated);
        QCOMPARE(r2.taskId, r.taskId);
    }

    void taskGraphRejectsOversizedText()
    {
        orchestrator::TaskGraph g;
        orchestrator::TaskRecord longTitle;
        longTitle.title = QString(121, QLatin1Char('t'));
        longTitle.prompt = QStringLiteral("x");
        longTitle.idempotencyKey = QStringLiteral("key-longtitle");
        QVERIFY(!g.addTask(longTitle).ok);
        orchestrator::TaskRecord longPrompt;
        longPrompt.title = QStringLiteral("ok");
        longPrompt.prompt = QString(32769, QLatin1Char('p'));
        longPrompt.idempotencyKey = QStringLiteral("key-longprompt");
        QVERIFY(!g.addTask(longPrompt).ok);
    }

    void taskGraphClampsPriority()
    {
        orchestrator::TaskGraph g;
        orchestrator::TaskRecord high;
        high.title = QStringLiteral("High");
        high.prompt = QStringLiteral("x");
        high.idempotencyKey = QStringLiteral("key-high-1");
        high.priority = 99;
        const auto rh = g.addTask(high);
        QVERIFY(rh.ok);
        QCOMPARE(g.find(rh.taskId)->priority, 10);
        orchestrator::TaskRecord low;
        low.title = QStringLiteral("Low");
        low.prompt = QStringLiteral("x");
        low.idempotencyKey = QStringLiteral("key-low-01");
        low.priority = -99;
        const auto rl = g.addTask(low);
        QVERIFY(rl.ok);
        QCOMPARE(g.find(rl.taskId)->priority, -10);
    }

    void taskRecordFromJsonNormalizesUnknownWorkspace()
    {
        const auto bad = orchestrator::TaskRecord::fromJson(QJsonObject{
            { QStringLiteral("task_id"), QStringLiteral("t1") },
            { QStringLiteral("workspace"), QStringLiteral("bogus") } });
        QCOMPARE(bad.workspaceMode, QStringLiteral("new"));
        const auto ro = orchestrator::TaskRecord::fromJson(QJsonObject{
            { QStringLiteral("workspace"), QStringLiteral("readonly") } });
        QCOMPARE(ro.workspaceMode, QStringLiteral("readonly"));
    }

    void taskBudgetClampsOverflow()
    {
        const auto b = orchestrator::TaskBudget::fromJson(QJsonObject{
            { QStringLiteral("max_tokens"), -5 },
            { QStringLiteral("max_cost_micros"), -7 },
            { QStringLiteral("max_minutes"), 999999999 } });
        QCOMPARE(b.maxTokens, 0);
        QCOMPARE(b.maxCostMicros, 0);
        QCOMPARE(b.maxMinutes, 35791);
        QCOMPARE(b.toJson().value(QStringLiteral("max_minutes")).toInt(), 35791);
    }

    void taskGraphResumeEpoch()
    {
        orchestrator::TaskGraph g;
        orchestrator::TaskRecord t;
        t.title = QStringLiteral("Long");
        t.prompt = QStringLiteral("Work");
        t.idempotencyKey = QStringLiteral("key-resume-1");
        const auto r = g.addTask(t);
        QVERIFY(r.ok);
        auto *rec = g.find(r.taskId);
        rec->status = QStringLiteral("working");
        rec->bootEpoch = 1;

        const QStringList inter = g.markInterruptedFromOldEpoch(2);
        QCOMPARE(inter, QStringList{ r.taskId });
        QCOMPARE(g.find(r.taskId)->status, QStringLiteral("interrupted"));
        const QStringList requeued = g.requeueInterrupted();
        QCOMPARE(requeued, QStringList{ r.taskId });
        QCOMPARE(g.find(r.taskId)->status, QStringLiteral("queued"));
    }

    void routerDiversityQuotaAndCircuitBreaker()
    {
        router::AgentRouter rt;
        rt.setCircuitThreshold(2);
        rt.setFailureCooldownMs(60000);
        rt.setQuotaCooldownMs(120000);

        router::ProfileEntry claude;
        claude.profile.id = QStringLiteral("claude-haiku");
        claude.profile.agent = QStringLiteral("claude-code");
        claude.profile.model = QStringLiteral("haiku");
        router::ProfileEntry oc;
        oc.profile.id = QStringLiteral("oc-ds");
        oc.profile.agent = QStringLiteral("opencode");
        oc.profile.model = QStringLiteral("opencode-go/deepseek-v4.1-flash");

        rt.setProfiles({ claude, oc });
        rt.setRoleOrder(QStringLiteral("implement"), { QStringLiteral("claude-haiku"), QStringLiteral("oc-ds") }, router::Strategy::Rotate);
        rt.setRoleOrder(QStringLiteral("review"), { QStringLiteral("claude-haiku"), QStringLiteral("oc-ds") }, router::Strategy::Failover);

        // Diversity: exclude claude-code picks opencode.
        router::SelectionRequest req;
        req.role = QStringLiteral("review");
        req.excludeProviders = { QStringLiteral("claude-code") };
        QCOMPARE(rt.select(req, 1000), QStringLiteral("oc-ds"));

        // Quota exhaustion moves oc-ds to cooldown.
        rt.recordFailure(QStringLiteral("oc-ds"), true, QStringLiteral("429 quota"), 1000);
        QCOMPARE(rt.select(req, 2000), QString());
        // Still available for claude-haiku without excludeProviders.
        req.excludeProviders.clear();
        QCOMPARE(rt.select(req, 2000), QStringLiteral("claude-haiku"));

        // Warm tie-break prefers warm session.
        rt.clearCooldown(QStringLiteral("oc-ds"));
        rt.setWarm(QStringLiteral("oc-ds"), true);
        req.strategy = router::Strategy::LeastLoaded;
        QCOMPARE(rt.select(req, 3000), QStringLiteral("oc-ds"));
    }

    void busImmediatePushDedupeAndPriority()
    {
        bus::AgentBus b;
        QStringList received;
        b.registerRecipient(QStringLiteral("principal:a"), true, [&](const bus::Envelope &e, bool warm) {
            QVERIFY(warm);
            received << e.body;
        });

        bus::Envelope e1;
        e1.from = QStringLiteral("principal:orch");
        e1.to = QStringLiteral("principal:a");
        e1.kind = QStringLiteral("ask");
        e1.body = QStringLiteral("msg-1");
        e1.dedupeKey = QStringLiteral("dup-1");
        const auto r1 = b.send(e1);
        QVERIFY(r1.delivered);
        QVERIFY(r1.warm);
        QVERIFY(!r1.deduplicated);

        // Duplicate key ignored.
        const auto rDup = b.send(e1);
        QVERIFY(rDup.deduplicated);
        QCOMPARE(received.size(), 1);

        // While busy, messages queue by priority desc.
        bus::Envelope low;
        low.from = QStringLiteral("p:o"); low.to = QStringLiteral("principal:a");
        low.body = QStringLiteral("low"); low.priority = 1;
        bus::Envelope high;
        high.from = QStringLiteral("p:o"); high.to = QStringLiteral("principal:a");
        high.body = QStringLiteral("high"); high.priority = 9;
        b.send(low);
        b.send(high);
        QCOMPARE(b.queueLength(QStringLiteral("principal:a")), 2);

        b.setRecipientState(QStringLiteral("principal:a"), true, false);
        QCOMPARE(received, QStringList({ QStringLiteral("msg-1"), QStringLiteral("high") }));
        b.setRecipientState(QStringLiteral("principal:a"), true, false);
        QCOMPARE(received, QStringList({ QStringLiteral("msg-1"), QStringLiteral("high"), QStringLiteral("low") }));

        const QString h = bus::HandoffComposer::compose(QStringLiteral("p:1"), QStringLiteral("p:2"),
                                                        QStringLiteral("demo"), QStringLiteral("t1"),
                                                        QStringLiteral("Feito"), QStringLiteral("Revisar"),
                                                        { { QStringLiteral("board"), {}, QStringLiteral("plano"), {}, {} } },
                                                        { QStringLiteral("item novo") });
        QVERIFY(h.contains(QStringLiteral("quadro:plano")));
        QVERIFY(h.contains(QStringLiteral("item novo")));
    }

    void hubScopesAndTransportSelection()
    {
        hub::HubServer hub;
        const auto orch = hub.createPrincipal(QStringLiteral("principal:orch"), {}, QStringLiteral("orchestrator"), 0);
        const auto rev = hub.createPrincipal(QStringLiteral("principal:rev"), QStringLiteral("t1"), QStringLiteral("review"), 1);

        QVERIFY(hub::HubServer::toolAllowed(orch, QStringLiteral("task_create")));
        QVERIFY(hub::HubServer::toolAllowed(orch, QStringLiteral("goal_status")));
        QVERIFY(hub::HubServer::toolAllowed(orch, QStringLiteral("goal_stop")));
        QVERIFY(!hub::HubServer::toolAllowed(rev, QStringLiteral("task_create")));
        QVERIFY(hub::HubServer::toolAllowed(rev, QStringLiteral("task_result")));
        QVERIFY(hub.authenticate(orch.token) != nullptr);
        QVERIFY(hub.authenticate(QStringLiteral("wrong")) == nullptr);

        // Transport negotiation: acp > http > stdio bridge.
        QTemporaryDir td;
        QString err;
        QVERIFY2(hub.start(td.path() + QStringLiteral("/hub.sock"), true, &err), qPrintable(err));
        const QJsonArray acpSrvs = hub.mcpServersForAgent(orch, QJsonObject{ { "mcpCapabilities", QJsonObject{ { "acp", true }, { "http", true } } } });
        QCOMPARE(acpSrvs.first().toObject().value("type").toString(), QStringLiteral("acp"));
        const QJsonArray httpSrvs = hub.mcpServersForAgent(orch, QJsonObject{ { "mcpCapabilities", QJsonObject{ { "http", true } } } });
        QCOMPARE(httpSrvs.first().toObject().value("type").toString(), QStringLiteral("http"));
        QVERIFY(httpSrvs.first().toObject().value("url").toString().startsWith(QStringLiteral("http://127.0.0.1:")));
        const QJsonArray stdioSrvs = hub.mcpServersForAgent(orch, QJsonObject{ { "mcpCapabilities", QJsonObject{} } }, QStringLiteral("/bin/zabotctl"));
        QCOMPARE(stdioSrvs.first().toObject().value("type").toString(), QStringLiteral("stdio"));
        hub.stop();
    }

    void storeBoardCasArtifactsAndGoalAlerts()
    {
        QTemporaryDir td;
        qputenv("ZABOT_DATA_DIR", td.path().toUtf8());
        orchestrator::OrchestratorStore store(td.path() + QStringLiteral("/runs/r1"));
        orchestrator::OrchestratorState st;
        st.runId = QStringLiteral("r1");

        int v = 0;
        QString err;
        QVERIFY(store.writeBoard(st, QStringLiteral("plan"), QStringLiteral("v1"), QStringLiteral("orch"), 0, &v, &err));
        QCOMPARE(v, 1);
        QVERIFY(!store.writeBoard(st, QStringLiteral("plan"), QStringLiteral("bad"), QStringLiteral("other"), 0, &v, &err));
        QVERIFY(store.writeBoard(st, QStringLiteral("plan"), QStringLiteral("v2"), QStringLiteral("other"), 1, &v, &err));
        QCOMPARE(v, 2);
        QVERIFY(!store.writeBoard(st, QStringLiteral("plan"), QString(4097, QLatin1Char('x')),
                                   QStringLiteral("other"), 2, &v, &err));
        QCOMPARE(st.board.value(QStringLiteral("plan")).version, 2);
        QCOMPARE(st.board.value(QStringLiteral("plan")).text, QStringLiteral("v2"));

        const auto art = store.putArtifact(st, QByteArray("hello world"), QStringLiteral("nota"), QStringLiteral("t1"));
        QByteArray out;
        bool trunc = false;
        orchestrator::ArtifactRecord meta;
        QVERIFY(store.getArtifact(st, art.artifactId, {}, 5, &meta, &out, &trunc));
        QCOMPARE(out, QByteArray("hello"));
        QVERIFY(trunc);

        // Goal alerts persistence & control status JSON.
        goals::control::appendGoalAlert(QStringLiteral("g1"), QStringLiteral("stalled"), QStringLiteral("3 iter sem melhora"));
        const QJsonArray alerts = goals::control::recentGoalAlerts(QStringLiteral("g1"), 5);
        QCOMPARE(alerts.size(), 1);
        QCOMPARE(alerts.first().toObject().value("kind").toString(), QStringLiteral("stalled"));
    }

    void workspaceCheckpointAndMergeCas()
    {
        QTemporaryDir td;
        const QString repo = td.path() + QStringLiteral("/repo");
        QDir().mkpath(repo);
        QCOMPARE(gitSync(repo, { "init", "-q", "-b", "main" }), 0);
        QCOMPARE(gitSync(repo, { "config", "user.name", "t" }), 0);
        QCOMPARE(gitSync(repo, { "config", "user.email", "t@example.invalid" }), 0);
        {
            QFile f(repo + QStringLiteral("/base.txt"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("base\n");
        }
        QCOMPARE(gitSync(repo, { "add", "-A" }), 0);
        QCOMPARE(gitSync(repo, { "commit", "-q", "-m", "init" }), 0);
        const QString base = gitOut(repo, { "rev-parse", "HEAD" });
        const QString targetRef = QStringLiteral("refs/zabot/run/t/head");
        QCOMPARE(gitSync(repo, { "update-ref", targetRef, base }), 0);

        const QString wt1 = td.path() + QStringLiteral("/wt1");
        const QString wt2 = td.path() + QStringLiteral("/wt2");
        for (const QString &wt : { wt1, wt2 })
            QCOMPARE(gitSync(repo, { "worktree", "add", "-q", "--detach", wt, base }), 0);

        {
            QFile f1(wt1 + QStringLiteral("/a.txt"));
            QVERIFY(f1.open(QIODevice::WriteOnly));
            f1.write("from-1\n");
            QFile f2(wt2 + QStringLiteral("/b.txt"));
            QVERIFY(f2.open(QIODevice::WriteOnly));
            f2.write("from-2\n");
        }

        // Checkpoint without touching index, then commit both and CAS-merge sequentially.
        QString cp1, c1, c2;
        bool cpOk = false, cm1 = false, cm2 = false;
        QEventLoop l2;
        workspace::CheckpointService::createCheckpoint(this, wt1, QStringLiteral("refs/zabot/cp/t/1/1"), QStringLiteral("cp"),
                                                       [&](bool ok, const QString &rev, const QString &) {
            cpOk = ok; cp1 = rev; l2.quit();
        });
        l2.exec();
        QVERIFY(cpOk && !cp1.isEmpty());

        QEventLoop l3;
        int lc = 2;
        workspace::WorktreeManager::commitAll(this, wt1, QStringLiteral("c1"), [&](bool ok, bool, const QString &c, const QString &) {
            cm1 = ok; c1 = c; if (--lc == 0) l3.quit();
        });
        workspace::WorktreeManager::commitAll(this, wt2, QStringLiteral("c2"), [&](bool ok, bool, const QString &c, const QString &) {
            cm2 = ok; c2 = c; if (--lc == 0) l3.quit();
        });
        l3.exec();
        QVERIFY(cm1 && cm2);

        workspace::MergeResult m1, m2;
        QEventLoop l4;
        workspace::MergeService::mergeCas(this, repo, targetRef, base, base, c1, QStringLiteral("m1"),
                                          [&](const workspace::MergeResult &r) { m1 = r; l4.quit(); });
        l4.exec();
        QCOMPARE(m1.status, workspace::MergeResult::Status::Merged);

        // Stale expected rev causes CasConflict.
        workspace::MergeResult stale;
        QEventLoop l5;
        workspace::MergeService::mergeCas(this, repo, targetRef, base, base, c2, QStringLiteral("stale"),
                                          [&](const workspace::MergeResult &r) { stale = r; l5.quit(); });
        l5.exec();
        QCOMPARE(stale.status, workspace::MergeResult::Status::CasConflict);

        // Current rev merges cleanly with both a.txt and b.txt present!
        QEventLoop l6;
        workspace::MergeService::mergeCas(this, repo, targetRef, m1.newCommit, base, c2, QStringLiteral("m2"),
                                          [&](const workspace::MergeResult &r) { m2 = r; l6.quit(); });
        l6.exec();
        QCOMPARE(m2.status, workspace::MergeResult::Status::Merged);
        QVERIFY(gitOut(repo, { "show", targetRef + QStringLiteral(":a.txt") }) == QStringLiteral("from-1"));
        QVERIFY(gitOut(repo, { "show", targetRef + QStringLiteral(":b.txt") }) == QStringLiteral("from-2"));
    }

    void commitAllIgnoresOnlyBytecode()
    {
        QTemporaryDir td;
        const QString repo = td.path() + QStringLiteral("/repo");
        QDir().mkpath(repo);
        QCOMPARE(gitSync(repo, { "init", "-q", "-b", "main" }), 0);
        QCOMPARE(gitSync(repo, { "config", "user.name", "t" }), 0);
        QCOMPARE(gitSync(repo, { "config", "user.email", "t@example.invalid" }), 0);
        {
            QFile f(repo + QStringLiteral("/base.txt"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("base\n");
        }
        QCOMPARE(gitSync(repo, { "add", "-A" }), 0);
        QCOMPARE(gitSync(repo, { "commit", "-q", "-m", "init" }), 0);
        const QString base = gitOut(repo, { "rev-parse", "HEAD" });
        QDir().mkpath(repo + QStringLiteral("/__pycache__"));
        {
            QFile f(repo + QStringLiteral("/__pycache__/only.pyc"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("bytecode\n");
        }
        bool ok = false, hasChanges = true;
        QString commit, error;
        QEventLoop loop;
        workspace::WorktreeManager::commitAll(this, repo, QStringLiteral("only caches"),
                                              [&](bool o, bool hc, const QString &c, const QString &e) {
            ok = o; hasChanges = hc; commit = c; error = e; loop.quit();
        });
        loop.exec();
        QVERIFY2(ok, qPrintable(error));
        QVERIFY(!hasChanges);
        QCOMPARE(commit, base);
        QCOMPARE(gitOut(repo, { "rev-list", "--count", "HEAD" }), QStringLiteral("1"));
    }

    void poolParsingShorthandAndObjects()
    {
        QTemporaryDir td;
        const QString proj = td.path() + QStringLiteral("/proj");
        QDir().mkpath(proj);

        // Alias normalization in launchFor("opencode-go") -> resolves same binary as "opencode".
        const accounts::AgentLaunch oc = accounts::launchFor(QStringLiteral("opencode"));
        const accounts::AgentLaunch ocg = accounts::launchFor(QStringLiteral("opencode-go"));
        if (oc.available()) {
            QVERIFY(ocg.available());
            QCOMPARE(ocg.program, oc.program);
            QVERIFY(ocg.args.contains(QStringLiteral("acp")));
        }

        // Structured JSON pool objects (explicit command so test works offline even without CLIs).
        const QJsonObject obj{
            { "name", "pool-test" },
            { "project", proj },
            { "goal", "Test pool" },
            { "pool", QJsonArray{
                QJsonObject{
                    { "provider", "opencode-go" },
                    { "model", "opencode-go/deepseek-v4.1-flash" },
                    { "effort", "high" },
                    { "max_concurrent", 2 },
                    { "command", "/bin/true" }
                },
                QJsonObject{
                    { "provider", "opencode" },
                    { "model", "opencode/deepseek-v4.1-flash-free" },
                    { "command", "/bin/true" }
                }
            } }
        };
        QStringList errors;
        const auto cfg = orchestrator::loadOrchestratorConfigFromJson(obj, td.path(), QString(), &errors);
        QVERIFY2(cfg.has_value(), qPrintable(errors.join(QStringLiteral("; "))));
        QVERIFY(cfg->fromPool);
        QVERIFY(cfg->autoEnabled);
        QVERIFY(cfg->autoConfig.spreadBusyLoad);
        QCOMPARE(cfg->profiles.size(), 2);
        QCOMPARE(cfg->profiles.at(0).profile.agent, QStringLiteral("opencode-go"));
        QCOMPARE(cfg->profiles.at(0).profile.model, QStringLiteral("opencode-go/deepseek-v4.1-flash"));
        QCOMPARE(cfg->profiles.at(0).profile.effort, QStringLiteral("high"));
        QCOMPARE(cfg->profiles.at(0).maxConcurrent, 2);
        QVERIFY(cfg->autoConfig.allowedModels.contains(QStringLiteral("opencode-go/deepseek-v4.1-flash")));
        QVERIFY(cfg->autoConfig.allowedModels.contains(QStringLiteral("opencode/deepseek-v4.1-flash-free")));
        QCOMPARE(cfg->roleStrategy.value(QStringLiteral("implement")), router::Strategy::Auto);

        if (oc.available()) {
            router::ProfileEntry pe;
            QString perr;
            QVERIFY2(orchestrator::OrchestratorConfig::parsePoolSpec(
                         QStringLiteral("opencode-go/deepseek-v4.1-flash@high#2"), &pe, &perr),
                     qPrintable(perr));
            QCOMPARE(pe.profile.agent, QStringLiteral("opencode-go"));
            QCOMPARE(pe.profile.model, QStringLiteral("opencode-go/deepseek-v4.1-flash"));
            QCOMPARE(pe.profile.effort, QStringLiteral("high"));
            QCOMPARE(pe.maxConcurrent, 2);
            QCOMPARE(pe.profile.command, oc.program);
        }
    }

    void rsiConfigValidation()
    {
        QTemporaryDir td;
        const QString proj = td.path() + QStringLiteral("/proj");
        QDir().mkpath(proj);

        // rsi.enabled without metric.command must fail validation.
        const QJsonObject badNoMetric{
            { "project", proj },
            { "goal", "Optimize" },
            { "pool", QJsonArray{ QJsonObject{ { "provider", "opencode" }, { "model", "opencode/deepseek-v4.1-flash-free" }, { "command", "/bin/true" } } } },
            { "rsi", QJsonObject{ { "enabled", true } } }
        };
        QStringList errs1;
        QVERIFY(!orchestrator::loadOrchestratorConfigFromJson(badNoMetric, td.path(), QString(), &errs1).has_value());

        // metric.pattern without capture group must fail validation.
        const QJsonObject badRegex{
            { "project", proj },
            { "goal", "Optimize" },
            { "pool", QJsonArray{ QJsonObject{ { "provider", "opencode" }, { "model", "opencode/deepseek-v4.1-flash-free" }, { "command", "/bin/true" } } } },
            { "metric", QJsonObject{ { "command", "echo 1" }, { "pattern", "[0-9]+" } } },
            { "rsi", QJsonObject{ { "enabled", true } } }
        };
        QStringList errs2;
        QVERIFY(!orchestrator::loadOrchestratorConfigFromJson(badRegex, td.path(), QString(), &errs2).has_value());

        // Valid RSI config allows maxTasks == 0 and maxWaves == 0, defaults best_candidate and .zabot/ guard.
        const QJsonObject okObj{
            { "project", proj },
            { "goal", "Optimize" },
            { "pool", QJsonArray{ QJsonObject{ { "provider", "opencode" }, { "model", "opencode/deepseek-v4.1-flash-free" }, { "command", "/bin/true" } } } },
            { "metric", QJsonObject{ { "command", "echo score=1" }, { "pattern", "score=([0-9]+)" }, { "direction", "minimize" }, { "target", 0 } } },
            { "rsi", QJsonObject{ { "enabled", true }, { "protected_paths", QJsonArray{ "bench/" } } } }
        };
        QStringList errs3;
        const auto cfg = orchestrator::loadOrchestratorConfigFromJson(okObj, td.path(), QString(), &errs3);
        QVERIFY2(cfg.has_value(), qPrintable(errs3.join(QStringLiteral("; "))));
        QCOMPARE(cfg->maxTasks, 0);
        QCOMPARE(cfg->maxOrchestratorTurns, 0);
        QCOMPARE(cfg->rsi.maxWaves, 0);
        QCOMPARE(cfg->rsi.selectionMode, QStringLiteral("best_candidate"));
        QVERIFY(cfg->rsi.serializeMetrics);
        QVERIFY(cfg->rsi.warmSlots);
        QVERIFY(cfg->rsi.protectedPaths.contains(QStringLiteral(".zabot/")));
        QVERIFY(cfg->rsi.protectedPaths.contains(QStringLiteral("bench/")));

        // Explicit false overrides for serialize_metrics and warm_slots.
        QJsonObject overrideObj = okObj;
        QJsonObject rsiOv = overrideObj.value("rsi").toObject();
        rsiOv.insert("serialize_metrics", false);
        rsiOv.insert("warm_slots", false);
        overrideObj.insert("rsi", rsiOv);
        QStringList errs4;
        const auto cfgOv = orchestrator::loadOrchestratorConfigFromJson(overrideObj, td.path(), QString(), &errs4);
        QVERIFY2(cfgOv.has_value(), qPrintable(errs4.join(QStringLiteral("; "))));
        QVERIFY(!cfgOv->rsi.serializeMetrics);
        QVERIFY(!cfgOv->rsi.warmSlots);
    }

    void routerSpreadsParallelPoolAndRespectsBusy()
    {
        router::AgentRouter rt;
        router::AutoConfig ac;
        ac.profile = router::AutoProfile::Value;
        ac.spreadBusyLoad = true;
        ac.considerEffort = false;
        rt.setAutoConfig(ac);

        router::ModelCatalog cat;
        router::ModelEntry m;
        m.id = QStringLiteral("test-m");
        m.provider = QStringLiteral("opencode");
        m.aliases = { QStringLiteral("test-m") };
        m.benchmarks.insert(QStringLiteral("swe_bench_verified"), 0.65);
        m.billing.mode = QStringLiteral("free");
        cat.upsertModel(m);
        rt.scoringEngine().setCatalog(cat);

        router::ProfileEntry a;
        a.profile.id = QStringLiteral("pool-a");
        a.profile.agent = QStringLiteral("opencode");
        a.profile.model = QStringLiteral("test-m");
        a.maxConcurrent = 1;
        router::ProfileEntry b = a;
        b.profile.id = QStringLiteral("pool-b");

        rt.setProfiles({ a, b });
        rt.setRoleOrder(QStringLiteral("implement"), { a.profile.id, b.profile.id }, router::Strategy::Auto);

        router::SelectionRequest req;
        req.role = QStringLiteral("implement");
        req.strategy = router::Strategy::Auto;

        const QString first = rt.select(req);
        QCOMPARE(first, QStringLiteral("pool-a"));
        rt.setBusyDelta(first, 1);

        // With pool-a busy, Task 2 spreads to pool-b.
        const QString second = rt.select(req);
        QCOMPARE(second, QStringLiteral("pool-b"));
        rt.setBusyDelta(second, 1);

        // Both busy: select() returns empty, hasBusyEnabledProfile() returns true.
        QVERIFY(rt.select(req).isEmpty());
        QVERIFY(rt.hasBusyEnabledProfile(QStringLiteral("implement")));
    }

    void hubToolSchemasMatchEngineContracts()
    {
        auto schemaOf = [](const QString &name) {
            return QJsonDocument::fromJson(hub::HubServer::schemaJsonForTool(name).toUtf8())
                    .object().value(QStringLiteral("inputSchema")).toObject();
        };
        auto enumOf = [](const QJsonObject &schema, const QString &prop) {
            QStringList out;
            for (const QJsonValue &v : schema.value(QStringLiteral("properties")).toObject()
                         .value(prop).toObject().value(QStringLiteral("enum")).toArray())
                out << v.toString();
            return out;
        };

        const QJsonObject create = schemaOf(QStringLiteral("task_create"));
        const QStringList createRoles = enumOf(create, QStringLiteral("role"));
        for (const QString &role : { QStringLiteral("implement"), QStringLiteral("algorithm"),
                                     QStringLiteral("heavy"), QStringLiteral("repair"),
                                     QStringLiteral("review"), QStringLiteral("test"),
                                     QStringLiteral("research"), QStringLiteral("integrate") })
            QVERIFY2(createRoles.contains(role), qPrintable(role));
        const QJsonObject budget = create.value(QStringLiteral("properties")).toObject()
                .value(QStringLiteral("budget")).toObject();
        QCOMPARE(budget.value(QStringLiteral("type")).toString(), QStringLiteral("object"));
        QVERIFY(budget.value(QStringLiteral("properties")).toObject().contains(QStringLiteral("max_minutes")));

        const QJsonObject wait = schemaOf(QStringLiteral("task_wait"));
        QCOMPARE(wait.value(QStringLiteral("properties")).toObject()
                         .value(QStringLiteral("timeout_s")).toObject()
                         .value(QStringLiteral("maximum")).toInt(), 300);

        const QStringList availRoles = enumOf(schemaOf(QStringLiteral("agents_available")), QStringLiteral("role"));
        for (const QString &role : { QStringLiteral("algorithm"), QStringLiteral("heavy"), QStringLiteral("repair") })
            QVERIFY2(availRoles.contains(role), qPrintable(role));
    }

    void storeRsiStateAndResultsTsv()
    {
        QTemporaryDir td;
        orchestrator::OrchestratorStore store(td.path());
        orchestrator::OrchestratorState st;
        st.runId = QStringLiteral("rsi-store-1");
        st.goal = QStringLiteral("Minimize cost");
        st.baselineMetric = 100.0;
        st.bestMetric = 42.5;
        st.bestRev = QStringLiteral("abc123def456");
        st.rsiWave = 3;
        st.wavesWithoutImprovement = 1;
        st.rsiKept = 2;
        st.rsiDiscarded = 1;

        orchestrator::RsiRecord rec;
        rec.wave = 2;
        rec.taskId = QStringLiteral("t2-x");
        rec.rev = QStringLiteral("abc123def456");
        rec.profile = QStringLiteral("opencode-go-deepseek-v4-1-flash");
        rec.effort = QStringLiteral("high");
        rec.metric = 42.5;
        rec.bestAfter = 42.5;
        rec.outcome = QStringLiteral("kept");
        rec.via = QStringLiteral("direct");
        rec.timestampMs = 1700000000000LL;
        st.rsiHistory.append(rec);

        QVERIFY(store.saveState(st));
        store.appendResultTsv(rec);

        const auto loaded = orchestrator::OrchestratorStore::loadState(td.path());
        QVERIFY(loaded.has_value());
        QCOMPARE(loaded->baselineMetric.value(), 100.0);
        QCOMPARE(loaded->bestMetric.value(), 42.5);
        QCOMPARE(loaded->bestRev, QStringLiteral("abc123def456"));
        QCOMPARE(loaded->rsiWave, 3);
        QCOMPARE(loaded->wavesWithoutImprovement, 1);
        QCOMPARE(loaded->rsiKept, 2);
        QCOMPARE(loaded->rsiDiscarded, 1);
        QCOMPARE(loaded->rsiHistory.size(), 1);
        QCOMPARE(loaded->rsiHistory.first().outcome, QStringLiteral("kept"));

        QFile tsv(store.path(QStringLiteral("results.tsv")));
        QVERIFY(tsv.open(QIODevice::ReadOnly));
        const QStringList lines = QString::fromUtf8(tsv.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        QCOMPARE(lines.size(), 2);
        QVERIFY(lines.at(0).startsWith(QLatin1String("timestamp\twave\ttask_id\t")));
        QVERIFY(lines.at(1).contains(QLatin1String("\t2\tt2-x\t")));
        QVERIFY(lines.at(1).contains(QLatin1String("\tkept\tdirect\t")));
    }
};

QTEST_MAIN(TestOrchestrator)
#include "tst_orchestrator.moc"
