#include "../../core/goals/RunSupport.h"
// zabotctl — the Zabot CLI: continuous goals (ADR-0010), dynamic graph orchestrator (ADR-0015),
// single-agent ACP facade, and stdio MCP hub bridge.

#include "AcpServer.h"
#include "CatalogCommands.h"
#include "DevCommands.h"
#include "EnterpriseCommands.h"
#include "HubBridge.h"
#include "ResearchCommands.h"
#include "core/i18n/Translator.h"
#include "core/goals/GoalControl.h"
#include "core/goals/GoalEngine.h"
#include "core/goals/GoalSpec.h"
#include "core/goals/RunStore.h"
#include "core/orchestrator/OrchestratorConfig.h"
#include "core/orchestrator/OrchestratorEngine.h"
#include "core/orchestrator/OrchestratorStore.h"
#include "core/policy/PolicyEngine.h"
#include "core/router/QuotaFeed.h"
#include "core/sandbox/NetProxy.h"
#include "core/store/ModelTelemetryStore.h"
#include "core/store/StoreWriter.h"
#include "core/workspace/Slots.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QProcess>
#include <QSaveFile>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTextStream>

#include <csignal>
#include <cstdio>
#include <sys/socket.h>
#include <unistd.h>

using namespace zabot::goals;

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

int usage(int code)
{
    QTextStream &o = code == 0 ? out() : err();
    o << "Uso:\n"
         "  zabotctl goal validate <goal.json>\n"
         "  zabotctl goal run <goal.json> [--run-id ID] [--accept-unsandboxed]\n"
         "  zabotctl goal resume <run_id> [--accept-unsandboxed]\n"
         "    (--accept-unsandboxed só é exigido quando a spec pede sandbox.mode \"none\" ou o bwrap não existe)\n"
         "  zabotctl goal stop|pause <run_id> [--reason TEXTO]\n"
         "  zabotctl goal status [<run_id>] [--json]\n"
         "  zabotctl goal list\n"
         "  zabotctl goal clean <run_id> [--all]   (remove worktrees e branches das faixas; --all também o run e o branch best)\n"
         "\n"
         "  zabotctl run start <orchestrator.json> [--goal TEXTO] [--pool SPEC ...] [--run-id ID] [--accept-unsandboxed]\n"
         "  zabotctl run resume <run_id> [--accept-unsandboxed]\n"
         "  zabotctl run stop <run_id> [--reason TEXTO]\n"
         "  zabotctl run status [<run_id>] [--json]\n"
         "  zabotctl run list\n"
         "  zabotctl run clean <run_id> [--all]   (apaga as pastas do run; o que não foi salvo vai para refs/zabot/rescue; --all apaga também o resultado)\n"
         "\n"
         "  zabotctl rsi start [<orchestrator.json>] --project DIR --goal TEXTO --pool SPEC ...\n"
         "      --metric-cmd CMD --metric-pattern REGEX [--direction minimize|maximize] [--target N]\n"
         "      [--verify-cmd CMD] [--protected PATH,...] [--auto-profile PERFIL]\n"
         "      [--min-delta N] [--samples N] [--confirm-samples N] [--max-waves N] [--max-concurrent N]\n"
         "      [--selection best_candidate|wave_integrate] [--turn-timeout S] [--max-hours H] [--run-id ID] [--accept-unsandboxed]\n"
         "  zabotctl rsi resume|pause|stop|status|list|clean ...\n"
         "  zabotctl research papers|start|resume|pause|status|archive|stop|prove ...   (ADR-0028)\n"
         "\n"
         "  zabotctl acp [--config <orchestrator.json>] [--accept-unsandboxed]\n"
         "  zabotctl hub-bridge --socket <caminho>   (lê ACP_HUB_TOKEN do ambiente)\n"
         "  zabotctl [--lang pt|en] daemon ping|status|drain|stop [--socket PATH] [--ssh USER@HOST] [--json]\n"
         "  zabotctl [--lang pt|en] audit verify|export|purge [--format jsonl|otlp|journald] [--out PATH] [--days N] [--json]\n"
         "  zabotctl [--lang pt|en] backup <dest.db> | restore <backup.db> [--dest PATH]\n"
         "  zabotctl [--lang pt|en] import-legacy <legacy_dir> [--json]\n"
         "  zabotctl [--lang pt|en] policy check|rules|add|remove ...\n"
         "  zabotctl [--lang pt|en] secret backend|list|set|get|delete|migrate ...\n"
         "  zabotctl [--lang pt|en] sandbox-test\n"
         "  zabotctl [--lang pt|en] scm pr|checks|comments|merge [--repo PATH] [--pr ID] [--json]\n"
         "  zabotctl [--lang pt|en] catalog list|show|sync|probe-efforts|keygen|sign|verify|check-missing ...\n"
         "  zabotctl [--lang pt|en] auto recommend|plan|calibrate|savings|set-quota|init --config <orchestrator.json> ...\n"
         "\n"
         "  zabotctl project|session|team|space|memory|disk ...   (modo dev; sem argumentos mostra a ajuda)\n"
         "\n"
         "Códigos de saída de goal/run: 0 concluído/meta atingida, 3 parado pelo responsável, 4 limite da spec, 2 falha de preparação.\n"
         "Dados: $ZABOT_DATA_DIR ou ~/.local/share/zabot-orq (goals/<run_id>/, runs/<run_id>/).\n";
    o.flush();
    return code;
}

QString optionValue(QStringList &args, const QString &name)
{
    const int i = args.indexOf(name);
    if (i < 0 || i + 1 >= args.size())
        return QString();
    const QString v = args.at(i + 1);
    args.removeAt(i + 1);
    args.removeAt(i);
    return v;
}

QStringList optionValues(QStringList &args, const QString &name)
{
    QStringList out;
    while (true) {
        const int i = args.indexOf(name);
        if (i < 0 || i + 1 >= args.size())
            break;
        const QString raw = args.at(i + 1);
        args.removeAt(i + 1);
        args.removeAt(i);
        for (const QString &part : raw.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            const QString s = part.trimmed();
            if (!s.isEmpty())
                out << s;
        }
    }
    return out;
}

bool takeFlag(QStringList &args, const QString &name)
{
    return args.removeAll(name) > 0;
}

QString runDirFor(const QString &runId)
{
    const QString root = goalsRoot();
    if (root.isEmpty() || !zabot::runs::validId(runId) || QFileInfo(root + '/' + runId).isSymLink())
        return {};
    return root + '/' + runId;
}

// pid of the active runner, or 0 if none holds the lock.
qint64 activePid(const QString &runDir)
{
    QLockFile lock(runDir + QStringLiteral("/run.lock"));
    lock.setStaleLockTime(0);
    if (lock.tryLock(0)) {
        lock.unlock();
        return 0;
    }
    qint64 pid = 0;
    QString host, app;
    lock.getLockInfo(&pid, &host, &app);
    return pid > 0 ? pid : -1;
}

QString fmtTime(qint64 ms)
{
    return ms > 0 ? QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QStringLiteral("—");
}

int cmdValidate(const QStringList &args)
{
    if (args.size() != 1)
        return usage(1);
    QStringList errors;
    const auto spec = loadGoalSpec(args.first(), &errors);
    if (!spec) {
        err() << "Spec inválida (" << args.first() << "):\n";
        for (const QString &e : std::as_const(errors))
            err() << "  - " << e << "\n";
        err().flush();
        return 1;
    }
    out() << "Spec válida: " << spec->name << "\n"
          << "  meta: " << spec->goalDescription << "\n"
          << "  métrica: " << spec->metricLabel() << "\n";
    if (spec->verify) {
        out() << "  verificação: " << spec->verify->command;
        if (spec->verify->repairTurns > 0)
            out() << " (até " << spec->verify->repairTurns << " turno(s) de conserto se falhar; ADR-0014)";
        out() << "\n";
    }
    out() << "  faixas paralelas: " << spec->lanes << "\n"
          << "  grafo (ordem topológica):\n";
    for (int i : spec->topoOrder) {
        const NodeSpec &n = spec->nodes[i];
        QStringList preds;
        for (int p : spec->preds[i])
            preds << spec->nodes[p].id;
        out() << "    - " << n.id << " ";
        if (n.type == NodeType::Agent)
            out() << "[agente, papel " << n.role << ", " << (n.access == NodeAccess::Read ? "leitura" : "escrita")
                  << (n.continueFrom.isEmpty() ? QString() : QStringLiteral(", continua ") + n.continueFrom) << "]";
        else
            out() << "[comando: " << n.command << "]";
        if (!preds.isEmpty())
            out() << " depois de " << preds.join(QStringLiteral(", "));
        out() << "\n";
    }
    out() << "  papéis:\n";
    for (auto it = spec->roles.begin(); it != spec->roles.end(); ++it) {
        QStringList agents;
        for (const QString &a : it->agents) {
            const AgentProfile &p = spec->agents.value(a);
            agents << QStringLiteral("%1 (%2%3)").arg(a, p.agent, p.model.isEmpty() ? QString() : QStringLiteral(" ") + p.model);
        }
        out() << "    - " << it.key() << " [" << assignName(it->assign) << "]: " << agents.join(QStringLiteral(", ")) << "\n";
    }
    if (!spec->monitorRole.isEmpty())
        out() << "  monitor: papel " << spec->monitorRole << " a cada " << spec->monitorEveryMinutes << " min / "
              << spec->monitorEveryIterations << " iterações\n";
    out() << "  protegidos: " << spec->protectedPaths.join(QStringLiteral(", ")) << "\n";
    if (spec->sandboxEnabled())
        out() << "  sandbox: bwrap (home " << (spec->sandbox.hideHome ? "oculto" : "visível") << ", rede dos agentes "
              << (spec->sandbox.agentNetwork ? "ligada" : "desligada") << ", rede dos comandos "
              << (spec->sandbox.commandNetwork ? "ligada" : "desligada") << ")\n";
    else
        out() << "  sandbox: NENHUMA (" << (spec->sandbox.mode == SandboxMode::None ? "sandbox.mode = none" : "bwrap não instalado")
              << "); exige --accept-unsandboxed\n";
    // Warnings: agent commands not found on PATH.
    for (auto it = spec->agents.begin(); it != spec->agents.end(); ++it) {
        const QString cmd = it->command;
        const bool found = cmd.contains(QLatin1Char('/')) ? QFileInfo(cmd).isExecutable()
                                                         : !QStandardPaths::findExecutable(cmd).isEmpty();
        if (!found)
            out() << "  aviso: o comando do agente \"" << it.key() << "\" (" << cmd << ") não foi encontrado.\n";
    }
    out().flush();
    return 0;
}

int sigFds[2] = { -1, -1 };

void onSignal(int)
{
    const char c = 1;
    [[maybe_unused]] const ssize_t n = ::write(sigFds[0], &c, 1);
}

bool sandboxGate(const GoalSpec &spec, bool accept)
{
    if (spec.sandboxEnabled())
        return true;
    if (!accept) {
        err() << "Recusado: este run ficaria sem sandbox ("
              << (spec.sandbox.mode == SandboxMode::None ? "sandbox.mode = none" : "bwrap não instalado")
              << "). Instale o bubblewrap ou aceite explicitamente com --accept-unsandboxed (ADR-0010).\n";
        return false;
    }
    return true;
}

int runEngine(GoalSpec spec, GoalEngine::Options opts)
{
    if (spec.sandboxEnabled()) {
        err() << "Sandbox: bwrap. Agentes e comandos veem a raiz somente leitura, /tmp privado"
              << (spec.sandbox.hideHome ? ", home oculto" : "") << " e gravam só no worktree da faixa e nos diretórios"
                 " de estado do próprio agente.\n";
    } else {
        err() << "AVISO: sem sandbox. Os agentes rodam com as permissões do seu usuário; o fs do ACP fica restrito ao\n"
                 "worktree, mas as ferramentas próprias do agente não. Prefira instalar o bubblewrap.\n";
    }
    err().flush();
    zabot::store::StoreWriter writer;
    bool writerOk = false;
    {
        QString dErr;
        const QString d = dataRoot(&dErr);
        if (!d.isEmpty()) {
            QDir().mkpath(d + QStringLiteral("/backups"));
            writerOk = writer.open(d + QStringLiteral("/zabot.db"), d + QStringLiteral("/backups"));
        }
    }
    zabot::sandbox::NetProxy proxy;
    QString proxyUrl;
    if (!spec.sandbox.allowHosts.isEmpty()) {
        proxy.setAllowHosts(spec.sandbox.allowHosts);
        QString pErr;
        if (proxy.start(0, &pErr)) {
            proxyUrl = proxy.proxyUrl();
            if (!sandbox::netnsRelayAvailable()) {
                err() << "AVISO: slirp4netns/pasta ausente; proxy HTTP CONNECT ativo via env em "
                      << proxyUrl << " (use fail_closed_network=true para --unshare-net estrito).\n";
            }
        }
    }
    GoalEngine engine(std::move(spec), opts);
    if (!proxyUrl.isEmpty())
        engine.setProxyUrl(proxyUrl);
    if (writerOk) {
        engine.setEventSink([&writer](const QString &type, const QString &stream, const QJsonObject &payload) {
            zabot::store::EventInput ev;
            ev.type = type;
            ev.streamId = stream;
            ev.payload = payload;
            writer.enqueueEvent(std::move(ev));
        });
        engine.setOutcomeSink([&writer](const QString &prof, const QString &ag, const QString &mod,
                                        const QString &role, const QString &effort,
                                        bool turnOk, bool hasVer, bool verOk, int rep, qint64 durMs) {
            writer.execWriteSync([&](zabot::store::Database &db, QString *e) {
                return zabot::store::ModelTelemetryStore::recordEffortOutcome(
                    db, prof, ag, mod, role, effort, turnOk, hasVer, verOk, rep, durMs, 0, e);
            });
        });
    }
    QObject::connect(&engine, &GoalEngine::log, [](const QString &line) {
        out() << line << "\n";
        out().flush();
    });
    QObject::connect(&engine, &GoalEngine::finished, [&writer, writerOk](int code) {
        if (writerOk)
            writer.flush(3000);
        QCoreApplication::exit(code);
    });

    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, sigFds) != 0) {
        err() << "Não foi possível preparar o tratamento de sinais.\n";
        return 2;
    }
    QSocketNotifier notifier(sigFds[1], QSocketNotifier::Read);
    int signalCount = 0;
    QObject::connect(&notifier, &QSocketNotifier::activated, [&]() {
        char c;
        [[maybe_unused]] const ssize_t n = ::read(sigFds[1], &c, 1);
        if (++signalCount == 1)
            engine.requestStop(QStringLiteral("sinal recebido (SIGINT/SIGTERM)"));
        else
            QCoreApplication::exit(GoalEngine::ExitStopped);
    });
    struct sigaction sa {};
    sa.sa_handler = onSignal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);

    QString error;
    if (!engine.start(&error)) {
        err() << error << "\n";
        return 2;
    }
    out() << "run_id: " << engine.runId() << "\n" << "dados: " << engine.runDir() << "\n";
    out().flush();
    return QCoreApplication::exec();
}

int cmdRun(QStringList args)
{
    const bool accept = takeFlag(args, QStringLiteral("--accept-unsandboxed"));
    const QString runId = optionValue(args, QStringLiteral("--run-id"));
    if (args.size() != 1)
        return usage(1);
    QStringList errors;
    auto spec = loadGoalSpec(args.first(), &errors);
    if (!spec) {
        for (const QString &e : std::as_const(errors))
            err() << "  - " << e << "\n";
        return 1;
    }
    if (!sandboxGate(*spec, accept))
        return 1;
    GoalEngine::Options opts;
    opts.runId = runId;
    return runEngine(std::move(*spec), opts);
}

int cmdResume(QStringList args)
{
    const bool accept = takeFlag(args, QStringLiteral("--accept-unsandboxed"));
    if (args.size() != 1)
        return usage(1);
    const QString dir = runDirFor(args.first());
    const auto state = RunStore::loadState(dir);
    if (!state) {
        err() << "Run " << args.first() << " não encontrado.\n";
        return 1;
    }
    QStringList errors;
    auto spec = loadGoalSpec(state->specPath, &errors);
    if (!spec) {
        err() << "A spec do run (" << state->specPath << ") não é mais válida:\n";
        for (const QString &e : std::as_const(errors))
            err() << "  - " << e << "\n";
        return 1;
    }
    if (!sandboxGate(*spec, accept))
        return 1;
    GoalEngine::Options opts;
    opts.runId = state->runId;
    opts.resume = true;
    return runEngine(std::move(*spec), opts);
}

int cmdStop(QStringList args)
{
    QString reason = optionValue(args, QStringLiteral("--reason"));
    if (args.size() != 1)
        return usage(1);
    const QString dir = runDirFor(args.first());
    auto state = RunStore::loadState(dir);
    if (!state) {
        err() << "Run " << args.first() << " não encontrado.\n";
        return 1;
    }
    if (reason.isEmpty())
        reason = QStringLiteral("pedido do responsável (zabotctl goal stop)");
    const qint64 pid = activePid(dir);
    if (pid == 0) {
        QLockFile lock(dir + "/run.lock");
        lock.setStaleLockTime(0);
        if (!lock.tryLock(0))
            return 1;
        state = RunStore::loadState(dir);
        if (!state)
            return 1;
        if (state->status == QLatin1String("running")) {
            state->status = QStringLiteral("stopped");
            state->stopReason = reason;
            RunStore store(dir);
            if (!store.recover() || !store.saveState(*state))
                return 1;
        }
        out() << "O run " << args.first() << " não está ativo (estado: " << state->status << ").\n";
        return 0;
    }
    QDir().mkpath(dir + QStringLiteral("/control"));
    QSaveFile f(dir + QStringLiteral("/control/stop"));
    QJsonObject o;
    o.insert("reason", reason);
    o.insert("at_ms", double(QDateTime::currentMSecsSinceEpoch()));
    if (!f.open(QIODevice::WriteOnly)) {
        err() << "Não foi possível gravar o pedido de parada.\n";
        return 1;
    }
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    f.commit();
    out() << "Pedido de parada enviado ao run " << args.first() << " (pid " << pid << ").\n";
    return 0;
}

void printState(const QString &dir, const RunState &s)
{
    const qint64 pid = activePid(dir);
    out() << "run: " << s.runId << "\n"
          << "  estado: " << s.status << (pid != 0 ? QStringLiteral(" (ativo, pid %1)").arg(pid) : QString())
          << (s.stopReason.isEmpty() ? QString() : QStringLiteral(" — ") + s.stopReason) << "\n"
          << "  iteração: " << s.iteration << " · tentativas " << s.attempts << " · mantidos " << s.kept
          << " · descartados " << s.discarded << " · faixas com falha " << s.failedLanes << "\n";
    if (s.lanes.size() > 1) {
        // Lanes run at their own pace (ADR-0012): show where each one is.
        QStringList perLane;
        for (int k = 0; k < s.lanes.size(); ++k)
            perLane << QStringLiteral("%1 → iteração %2").arg(k + 1).arg(s.lanes.at(k).iteration);
        out() << "  faixas: " << perLane.join(QStringLiteral(" · ")) << "\n";
    }
    out()
          << "  melhor: " << (s.bestMetric ? QString::number(*s.bestMetric, 'g', 10) : QStringLiteral("—"))
          << " em " << s.bestCommit.left(12) << " (iteração " << s.bestIteration
          << (s.lanes.size() > 1 && s.bestLane >= 0 ? QStringLiteral(", faixa %1").arg(s.bestLane + 1) : QString()) << ")\n"
          << "  branch: " << QString(s.bestRef).remove(QStringLiteral("refs/heads/")) << " em " << s.repoRoot << "\n"
          << "  atualizado: " << fmtTime(s.updatedAtMs) << "\n";
    if (!s.monitorNotes.isEmpty())
        out() << "  monitor: " << s.monitorNotes.left(300) << "\n";
    const QJsonArray alerts = zabot::goals::control::recentGoalAlerts(s.runId, 5);
    if (!alerts.isEmpty()) {
        out() << "  alertas recentes:\n";
        for (const QJsonValue &av : alerts) {
            const QJsonObject ao = av.toObject();
            out() << "    - [" << ao.value("kind").toString() << "] " << ao.value("summary").toString() << "\n";
        }
    }
    if (!s.health.isEmpty()) {
        out() << "  agentes:\n";
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        for (auto it = s.health.begin(); it != s.health.end(); ++it) {
            const AgentHealth &h = it.value();
            out() << "    - " << it.key() << ": " << h.turns << " turnos ok, " << h.failures << " falhas, "
                  << QString::number(h.busyMs / 1000.0, 'f', 0) << " s ocupado, tokens " << h.inputTokens << " entrada / "
                  << h.outputTokens << " saída / " << h.cachedReadTokens << " cache, " << h.toolCalls << " ferramentas"
                  << (h.cooldownUntilMs > nowMs ? QStringLiteral(" — esfriando até %1").arg(fmtTime(h.cooldownUntilMs)) : QString())
                  << "\n";
        }
    }
    out() << "  dados: " << dir << "\n";
}

int cmdStatus(QStringList args)
{
    const bool json = takeFlag(args, QStringLiteral("--json"));
    if (args.size() > 1)
        return usage(1);
    if (args.isEmpty()) {
        const QString root = goalsRoot();
        const QStringList ids = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
        bool any = false;
        for (const QString &id : ids) {
            const auto s = RunStore::loadState(root + QLatin1Char('/') + id);
            if (!s)
                continue;
            any = true;
            printState(root + QLatin1Char('/') + id, *s);
        }
        if (!any)
            out() << "Nenhum run em " << root << ".\n";
        return 0;
    }
    const QString dir = runDirFor(args.first());
    const auto s = RunStore::loadState(dir);
    if (!s) {
        err() << "Run " << args.first() << " não encontrado.\n";
        return 1;
    }
    if (json) {
        QJsonObject o = zabot::runs::liveStatus(dir, s->toJson());
        o.insert("active_pid", double(activePid(dir)));
        o.insert("alerts", zabot::goals::control::recentGoalAlerts(s->runId, 20));
        out() << QJsonDocument(o).toJson(QJsonDocument::Indented);
        return 0;
    }
    printState(dir, *s);
    return 0;
}

// Runs git synchronously (CLI, outside any UI thread).
int gitSync(const QString &cwd, const QStringList &args, QString *output = nullptr)
{
    QProcess p;
    p.setWorkingDirectory(cwd);
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(QStringLiteral("git"), args);
    if (!p.waitForFinished(120000)) {
        p.kill();
        return -1;
    }
    if (output)
        *output = QString::fromUtf8(p.readAll());
    return p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
}

// Removes the worktrees of a run that ended (ADR-0023): never forced; what nobody saved goes to a ref first.
bool retireFolders(const QString &runId, const QStringList &folders)
{
    bool all = true;
    for (const QString &folder : folders) {
        if (!QFileInfo::exists(folder))
            continue;
        if (QFileInfo(folder).isDir() && QDir(folder).isEmpty()) {
            QDir().rmdir(folder);
            continue;
        }
        QString rescued;
        const QString holding = zabot::goals::dataRoot() + QStringLiteral("/holding/%1-%2-%3")
                                        .arg(QDateTime::currentMSecsSinceEpoch()).arg(runId, QFileInfo(folder).fileName());
        const zabot::workspace::Removal r = zabot::workspace::retireWorktree(folder, holding, &rescued);
        if (!rescued.isEmpty())
            out() << "Havia trabalho não salvo em " << folder << ". Ele está guardado em " << rescued << ".\n";
        if (!r.moved.isEmpty())
            out() << "Arquivos ignorados pelo git foram guardados por 7 dias em " << holding << ".\n";
        if (!r.ok) {
            err() << "Pasta mantida: " << folder << " (" << r.reason << ").\n";
            all = false;
        }
    }
    return all;
}

QStringList subfolders(const QString &dir)
{
    QStringList l;
    for (const QFileInfo &f : QDir(dir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        l << f.absoluteFilePath();
    return l;
}

int cmdClean(QStringList args)
{
    const bool all = takeFlag(args, QStringLiteral("--all"));
    if (args.size() != 1)
        return usage(1);
    const QString dir = runDirFor(args.first());
    const auto s = RunStore::loadState(dir);
    if (!s) {
        err() << "Run " << args.first() << " não encontrado.\n";
        return 1;
    }
    if (activePid(dir) != 0) {
        err() << "O run " << args.first() << " está ativo; pare-o antes (zabotctl goal stop).\n";
        return 1;
    }
    const QString repo = s->repoRoot;
    if (!repo.isEmpty() && QFileInfo(repo).isDir()) {
        if (!retireFolders(s->runId, subfolders(dir + QStringLiteral("/lanes"))))
            return 1;
        gitSync(repo, { QStringLiteral("worktree"), QStringLiteral("prune") });
        QString refs;
        gitSync(repo, { QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)"),
                        QStringLiteral("refs/heads/zabot/goal/%1/").arg(s->runId) }, &refs);
        for (const QString &ref : refs.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            if (ref == s->bestRef && !all)
                continue;
            gitSync(repo, { QStringLiteral("update-ref"), QStringLiteral("-d"), ref });
        }
    }
    QDir().rmdir(dir + QStringLiteral("/lanes"));
    if (all) {
        QDir(dir).removeRecursively();
        out() << "Run " << args.first() << " removido, inclusive o branch do melhor resultado.\n";
    } else {
        out() << "Worktrees e branches das faixas removidos. O melhor resultado continua em "
              << QString(s->bestRef).remove(QStringLiteral("refs/heads/")) << ".\n";
    }
    return 0;
}

int cmdList()
{
    const QString root = goalsRoot();
    const QStringList ids = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
    for (const QString &id : ids) {
        const auto s = RunStore::loadState(root + QLatin1Char('/') + id);
        if (!s)
            continue;
        const qint64 pid = activePid(root + QLatin1Char('/') + id);
        out() << id << "\t" << s->status << (pid != 0 ? QStringLiteral("*") : QString()) << "\titer " << s->iteration
              << "\tmelhor " << (s->bestMetric ? QString::number(*s->bestMetric, 'g', 10) : QStringLiteral("—")) << "\t"
              << fmtTime(s->updatedAtMs) << "\n";
    }
    return 0;
}

// ---------------------------------------------------------------------------------------------
// zabotctl run (dynamic graph orchestrator, ADR-0015)

QString orchRunDirFor(const QString &runId)
{
    const QString root = zabot::orchestrator::runsRoot();
    if (root.isEmpty() || !zabot::runs::validId(runId) || QFileInfo(root + '/' + runId).isSymLink())
        return {};
    return root + '/' + runId;
}

int runOrchestratorEngine(zabot::orchestrator::OrchestratorConfig cfg,
                          zabot::orchestrator::OrchestratorEngine::Options opts)
{
    using zabot::orchestrator::OrchestratorEngine;
    opts.zabotctlPath = QCoreApplication::applicationFilePath();

    // Wire StoreWriter, PolicyEngine, tool SHA-256 pinning, QuotaFeed, and NetProxy automatically (ADR-0020).
    zabot::store::StoreWriter writer;
    zabot::policy::PolicyEngine policy;
    bool writerOk = false;
    QString dErr;
    const QString dataDir = dataRoot(&dErr);
    if (!dataDir.isEmpty()) {
        QDir().mkpath(dataDir + QStringLiteral("/backups"));
        writerOk = writer.open(dataDir + QStringLiteral("/zabot.db"), dataDir + QStringLiteral("/backups"));
        policy.setProjectRoot(cfg.projectPath);
        policy.reload();
        if (writerOk) {
            zabot::store::Database ro;
            if (ro.open(dataDir + QStringLiteral("/zabot.db"), true))
                policy.reloadFromDb(ro);
        }
    }
    zabot::sandbox::NetProxy proxy;
    QString proxyUrl;
    if (!cfg.sandbox.allowHosts.isEmpty()) {
        proxy.setAllowHosts(cfg.sandbox.allowHosts);
        QString pErr;
        if (proxy.start(0, &pErr)) {
            proxyUrl = proxy.proxyUrl();
            if (!sandbox::netnsRelayAvailable()) {
                err() << "AVISO: slirp4netns/pasta ausente; proxy HTTP CONNECT ativo via env em "
                      << proxyUrl << " (use fail_closed_network=true para --unshare-net estrito).\n";
            }
        }
    }

    OrchestratorEngine engine(std::move(cfg), opts);
    if (!proxyUrl.isEmpty())
        engine.setProxyUrl(proxyUrl);
    if (!dataDir.isEmpty()) {
        const QString qPath = zabot::router::QuotaFeed::defaultPath(dataDir);
        if (QFileInfo::exists(qPath))
            zabot::router::QuotaFeed::applyToRouter(engine.router(), zabot::router::QuotaFeed::loadFromFile(qPath));
    }
    engine.setPolicyHook([&policy](const zabot::hub::Principal &p, const QString &toolName,
                                   const QJsonObject &, QString *reason) {
        const auto d = policy.evaluate(QStringLiteral("mcp.call:hub/") + toolName, toolName, p.role, p.principalId);
        if (reason) *reason = d.reason;
        if (d.effect == zabot::policy::Effect::Deny) return zabot::hub::PolicyAction::Deny;
        if (d.effect == zabot::policy::Effect::Ask) return zabot::hub::PolicyAction::Ask;
        return zabot::hub::PolicyAction::Allow;
    });
    if (writerOk) {
        engine.setToolPinHook([&writer, &policy](const QString &srv, const QString &tool,
                                                 const QString &schemaJson, QString *reason) {
            zabot::policy::ToolPinStatus st = zabot::policy::ToolPinStatus::Match;
            QString pinErr;
            writer.execWriteSync([&](zabot::store::Database &db, QString *e) {
                st = policy.verifyOrPinTool(db, srv, tool, schemaJson, true, nullptr, nullptr, &pinErr);
                if (st == zabot::policy::ToolPinStatus::Changed && e)
                    *e = pinErr;
                return st != zabot::policy::ToolPinStatus::Changed;
            }, &pinErr);
            if (st == zabot::policy::ToolPinStatus::Changed) {
                if (reason) *reason = pinErr;
                return false;
            }
            return true;
        });
        engine.setEventSink([&writer](const QString &type, const QString &stream, const QJsonObject &payload) {
            zabot::store::EventInput ev;
            ev.type = type;
            ev.streamId = stream;
            ev.payload = payload;
            writer.enqueueEvent(std::move(ev));
        });
        engine.setOutcomeSink([&writer](const QString &prof, const QString &ag, const QString &mod,
                                        const QString &role, const QString &effort,
                                        bool turnOk, bool hasVer, bool verOk, int rep, qint64 durMs) {
            writer.execWriteSync([&](zabot::store::Database &db, QString *e) {
                return zabot::store::ModelTelemetryStore::recordEffortOutcome(
                    db, prof, ag, mod, role, effort, turnOk, hasVer, verOk, rep, durMs, 0, e);
            });
        });
    }
    QObject::connect(&engine, &OrchestratorEngine::log, [](const QString &line) {
        out() << line << "\n";
        out().flush();
    });
    QObject::connect(&engine, &OrchestratorEngine::textDelta, [](const QString &chunk) {
        out() << chunk;
        out().flush();
    });
    QObject::connect(&engine, &OrchestratorEngine::finished, [&writer, writerOk](int code) {
        if (writerOk)
            writer.flush(3000);
        out() << "\n";
        out().flush();
        QCoreApplication::exit(code);
    });

    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, sigFds) != 0) {
        err() << "Não foi possível preparar o tratamento de sinais.\n";
        return 2;
    }
    QSocketNotifier notifier(sigFds[1], QSocketNotifier::Read);
    int signalCount = 0;
    QObject::connect(&notifier, &QSocketNotifier::activated, [&]() {
        char c;
        [[maybe_unused]] const ssize_t n = ::read(sigFds[1], &c, 1);
        if (++signalCount == 1)
            engine.requestStop(QStringLiteral("sinal recebido (SIGINT/SIGTERM)"));
        else
            QCoreApplication::exit(OrchestratorEngine::ExitStopped);
    });
    struct sigaction sa {};
    sa.sa_handler = onSignal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);

    QString error;
    if (!engine.start(&error)) {
        err() << error << "\n";
        return 2;
    }
    out() << "run_id: " << engine.runId() << "\n" << "dados: " << engine.runDir() << "\n";
    out().flush();
    return QCoreApplication::exec();
}

int cmdOrchStart(QStringList args, bool rsiMode)
{
    const bool accept = takeFlag(args, QStringLiteral("--accept-unsandboxed"));
    const QString runId = optionValue(args, QStringLiteral("--run-id"));
    const QString goalOverride = optionValue(args, QStringLiteral("--goal"));
    const QString projectOpt = optionValue(args, QStringLiteral("--project"));
    const QStringList poolOpts = optionValues(args, QStringLiteral("--pool"));
    const QString autoProfileOpt = optionValue(args, QStringLiteral("--auto-profile"));
    const QString metricCmdOpt = optionValue(args, QStringLiteral("--metric-cmd"));
    const QString metricPatternOpt = optionValue(args, QStringLiteral("--metric-pattern"));
    const QString directionOpt = optionValue(args, QStringLiteral("--direction"));
    const QString targetOpt = optionValue(args, QStringLiteral("--target"));
    const QString minDeltaOpt = optionValue(args, QStringLiteral("--min-delta"));
    const QString samplesOpt = optionValue(args, QStringLiteral("--samples"));
    const QString confirmSamplesOpt = optionValue(args, QStringLiteral("--confirm-samples"));
    const QString verifyCmdOpt = optionValue(args, QStringLiteral("--verify-cmd"));
    const QStringList protectedOpts = optionValues(args, QStringLiteral("--protected"));
    const QString maxWavesOpt = optionValue(args, QStringLiteral("--max-waves"));
    const QString maxConcurrentOpt = optionValue(args, QStringLiteral("--max-concurrent"));
    const QString selectionOpt = optionValue(args, QStringLiteral("--selection"));
    const QString turnTimeoutOpt = optionValue(args, QStringLiteral("--turn-timeout"));
    const QString maxHoursOpt = optionValue(args, QStringLiteral("--max-hours"));

    if (args.size() > 1)
        return usage(1);

    QJsonObject docObj;
    QString cfgDir = QDir::currentPath();
    QString cfgPath;
    if (args.size() == 1) {
        QFile f(args.first());
        if (!f.open(QIODevice::ReadOnly)) {
            err() << "Não foi possível ler " << args.first() << ": " << f.errorString() << "\n";
            return 1;
        }
        QJsonParseError pe{};
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
        if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
            err() << "JSON inválido em " << args.first() << ": " << pe.errorString() << "\n";
            return 1;
        }
        docObj = doc.object();
        const QFileInfo fi(args.first());
        cfgDir = fi.absolutePath();
        cfgPath = fi.absoluteFilePath();
    } else if (!rsiMode && poolOpts.isEmpty()) {
        return usage(1);
    }

    if (!projectOpt.isEmpty())
        docObj.insert(QStringLiteral("project"), QFileInfo(projectOpt).absoluteFilePath());
    else if (!docObj.contains(QStringLiteral("project")))
        docObj.insert(QStringLiteral("project"), QDir::currentPath());

    if (!goalOverride.isEmpty())
        docObj.insert(QStringLiteral("goal"), goalOverride);
    if (!docObj.contains(QStringLiteral("name")))
        docObj.insert(QStringLiteral("name"), rsiMode ? QStringLiteral("rsi-run") : QStringLiteral("orchestrator-run"));

    if (!poolOpts.isEmpty()) {
        QJsonArray pArr;
        for (const QString &ps : poolOpts)
            pArr.append(ps);
        docObj.insert(QStringLiteral("pool"), pArr);
    }
    if (!autoProfileOpt.isEmpty()) {
        QJsonObject ao = docObj.value(QStringLiteral("auto")).toObject();
        ao.insert(QStringLiteral("enabled"), true);
        ao.insert(QStringLiteral("profile"), autoProfileOpt);
        docObj.insert(QStringLiteral("auto"), ao);
    }
    if (!metricCmdOpt.isEmpty() || !metricPatternOpt.isEmpty() || !directionOpt.isEmpty() || !targetOpt.isEmpty()) {
        QJsonObject mo = docObj.value(QStringLiteral("metric")).toObject();
        if (!metricCmdOpt.isEmpty()) mo.insert(QStringLiteral("command"), metricCmdOpt);
        if (!metricPatternOpt.isEmpty()) mo.insert(QStringLiteral("pattern"), metricPatternOpt);
        if (!directionOpt.isEmpty()) mo.insert(QStringLiteral("direction"), directionOpt);
        if (!targetOpt.isEmpty()) {
            bool ok = false;
            const double tv = targetOpt.toDouble(&ok);
            if (!ok) {
                err() << "Valor inválido em --target: " << targetOpt << "\n";
                return 1;
            }
            mo.insert(QStringLiteral("target"), tv);
        }
        docObj.insert(QStringLiteral("metric"), mo);
    }
    if (!verifyCmdOpt.isEmpty()) {
        QJsonObject vo = docObj.value(QStringLiteral("verify")).toObject();
        vo.insert(QStringLiteral("command"), verifyCmdOpt);
        docObj.insert(QStringLiteral("verify"), vo);
    }
    const bool hasRsiFlag = rsiMode || !minDeltaOpt.isEmpty() || !samplesOpt.isEmpty()
            || !confirmSamplesOpt.isEmpty() || !protectedOpts.isEmpty()
            || !maxWavesOpt.isEmpty() || !selectionOpt.isEmpty();
    if (hasRsiFlag) {
        QJsonObject ro = docObj.value(QStringLiteral("rsi")).toObject();
        if (!ro.contains(QStringLiteral("enabled")))
            ro.insert(QStringLiteral("enabled"), true);
        if (rsiMode)
            ro.insert(QStringLiteral("enabled"), true);
        if (!minDeltaOpt.isEmpty()) ro.insert(QStringLiteral("min_delta"), minDeltaOpt.toDouble());
        if (!samplesOpt.isEmpty()) ro.insert(QStringLiteral("samples"), samplesOpt.toInt());
        if (!confirmSamplesOpt.isEmpty()) ro.insert(QStringLiteral("confirm_samples"), confirmSamplesOpt.toInt());
        if (!maxWavesOpt.isEmpty()) ro.insert(QStringLiteral("max_waves"), maxWavesOpt.toInt());
        if (!selectionOpt.isEmpty()) ro.insert(QStringLiteral("selection_mode"), selectionOpt);
        if (!protectedOpts.isEmpty()) {
            QJsonArray pa = ro.value(QStringLiteral("protected_paths")).toArray();
            for (const QString &p : protectedOpts)
                pa.append(p);
            ro.insert(QStringLiteral("protected_paths"), pa);
        }
        docObj.insert(QStringLiteral("rsi"), ro);
    }
    if (!maxConcurrentOpt.isEmpty() || !turnTimeoutOpt.isEmpty() || !maxHoursOpt.isEmpty()) {
        QJsonObject lo = docObj.value(QStringLiteral("limits")).toObject();
        if (!maxConcurrentOpt.isEmpty()) lo.insert(QStringLiteral("max_concurrent"), maxConcurrentOpt.toInt());
        if (!turnTimeoutOpt.isEmpty()) lo.insert(QStringLiteral("turn_timeout_s"), turnTimeoutOpt.toInt());
        if (!maxHoursOpt.isEmpty()) lo.insert(QStringLiteral("max_hours"), maxHoursOpt.toDouble());
        docObj.insert(QStringLiteral("limits"), lo);
    }

    const QString effectiveRunId = runId.isEmpty()
            ? zabot::orchestrator::OrchestratorEngine::newRunId(docObj.value(QStringLiteral("name")).toString(QStringLiteral("rsi-run")))
            : runId;
    const bool synthesizedOrPatched = cfgPath.isEmpty() || !poolOpts.isEmpty() || !metricCmdOpt.isEmpty()
            || !targetOpt.isEmpty() || !maxWavesOpt.isEmpty() || !protectedOpts.isEmpty()
            || !verifyCmdOpt.isEmpty() || rsiMode;
    QString effectiveCfgPath = cfgPath;
    if (!zabot::runs::validId(effectiveRunId))
        return usage(1);
    if (synthesizedOrPatched)
        effectiveCfgPath = orchRunDirFor(effectiveRunId) + "/config.json";

    QStringList errors;
    auto cfg = zabot::orchestrator::loadOrchestratorConfigFromJson(docObj, cfgDir, effectiveCfgPath, &errors);
    if (!cfg) {
        for (const QString &e : std::as_const(errors))
            err() << "  - " << e << "\n";
        return 1;
    }
    if (!cfg->sandboxEnabled() && !accept) {
        err() << "Recusado: este run ficaria sem sandbox. Instale o bubblewrap ou use --accept-unsandboxed (ADR-0015).\n";
        return 1;
    }
    zabot::orchestrator::OrchestratorEngine::Options opts;
    opts.runId = effectiveRunId;
    if (synthesizedOrPatched) {
        docObj.insert("project", cfg->projectPath);
        if (!cfg->instructionsPath.isEmpty())
            docObj.insert("instructions", cfg->instructionsPath);
        opts.configSnapshot = docObj;
    }
    opts.goalOverride = goalOverride;
    return runOrchestratorEngine(std::move(*cfg), opts);
}

int cmdOrchResume(QStringList args)
{
    const bool accept = takeFlag(args, QStringLiteral("--accept-unsandboxed"));
    if (args.size() != 1)
        return usage(1);
    const QString dir = orchRunDirFor(args.first());
    const auto state = zabot::orchestrator::OrchestratorStore::loadState(dir);
    if (!state) {
        err() << "Run " << args.first() << " não encontrado.\n";
        return 1;
    }
    QStringList errors;
    auto cfg = zabot::orchestrator::loadOrchestratorConfig(state->configPath, &errors);
    if (!cfg) {
        err() << "Não foi possível carregar a configuração (" << state->configPath << "):\n";
        for (const QString &e : std::as_const(errors))
            err() << "  - " << e << "\n";
        return 1;
    }
    if (!cfg->sandboxEnabled() && !accept) {
        err() << "Recusado: este run ficaria sem sandbox. Instale o bubblewrap ou use --accept-unsandboxed.\n";
        return 1;
    }
    zabot::orchestrator::OrchestratorEngine::Options opts;
    opts.runId = state->runId;
    opts.resume = true;
    opts.goalOverride = state->goal;
    return runOrchestratorEngine(std::move(*cfg), opts);
}

int cmdOrchStop(QStringList args)
{
    QString reason = optionValue(args, QStringLiteral("--reason"));
    if (args.size() != 1)
        return usage(1);
    const QString dir = orchRunDirFor(args.first());
    auto state = zabot::orchestrator::OrchestratorStore::loadState(dir);
    if (!state) {
        err() << "Run " << args.first() << " não encontrado.\n";
        return 1;
    }
    if (reason.isEmpty())
        reason = QStringLiteral("pedido do responsável (zabotctl run stop)");
    const qint64 pid = activePid(dir);
    if (pid == 0) {
        QLockFile lock(dir + "/run.lock");
        lock.setStaleLockTime(0);
        if (!lock.tryLock(0))
            return 1;
        state = zabot::orchestrator::OrchestratorStore::loadState(dir);
        if (!state)
            return 1;
        if (state->status == QLatin1String("running")) {
            state->status = QStringLiteral("stopped");
            state->stopReason = reason;
            zabot::orchestrator::OrchestratorStore store(dir);
            if (!store.recover() || !store.saveState(*state))
                return 1;
        }
        out() << "O run " << args.first() << " não está ativo (estado: " << state->status << ").\n";
        return 0;
    }
    QDir().mkpath(dir + QStringLiteral("/control"));
    QSaveFile f(dir + QStringLiteral("/control/stop"));
    QJsonObject o{ { "reason", reason }, { "at_ms", double(QDateTime::currentMSecsSinceEpoch()) } };
    if (!f.open(QIODevice::WriteOnly)) {
        err() << "Não foi possível gravar o pedido de parada.\n";
        return 1;
    }
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    f.commit();
    out() << "Pedido de parada enviado ao run " << args.first() << " (pid " << pid << ").\n";
    return 0;
}

void printOrchState(const QString &dir, const zabot::orchestrator::OrchestratorState &s)
{
    const qint64 pid = activePid(dir);
    const QJsonArray tasks = s.graph.value("tasks").toArray();
    out() << "run: " << s.runId << "\n"
          << "  estado: " << s.status << (pid != 0 ? QStringLiteral(" (ativo, pid %1)").arg(pid) : QString())
          << (s.stopReason.isEmpty() ? QString() : QStringLiteral(" — ") + s.stopReason) << "\n"
          << "  meta: " << s.goal.left(200) << "\n"
          << "  resultado: " << s.targetRef
          << " (" << s.targetRev.left(12) << ")\n"
          << "  tarefas: " << tasks.size() << " · turnos orquestrador: " << s.orchestratorTurns
          << " · handoffs: " << s.handoffs << " (" << s.warmHandoffs << " quentes)\n";
    if (s.baselineMetric || s.bestMetric || s.rsiWave > 0) {
        out() << "  RSI: onda " << s.rsiWave
              << " · baseline " << (s.baselineMetric ? QString::number(*s.baselineMetric, 'g', 10) : QStringLiteral("—"))
              << " · melhor " << (s.bestMetric ? QString::number(*s.bestMetric, 'g', 10) : QStringLiteral("—"))
              << (s.bestRev.isEmpty() ? QString() : QStringLiteral(" (") + s.bestRev.left(12) + QLatin1Char(')'))
              << " · aceitas " << s.rsiKept << " · descartadas " << s.rsiDiscarded
              << " · sem melhora " << s.wavesWithoutImprovement << "\n";
        const int start = qMax(0, int(s.rsiHistory.size()) - 5);
        for (int i = start; i < s.rsiHistory.size(); ++i) {
            const auto &r = s.rsiHistory.at(i);
            out() << "    [onda " << r.wave << "] " << (r.taskId.isEmpty() ? QStringLiteral("—") : r.taskId)
                  << " · " << (r.metric ? QString::number(*r.metric, 'g', 10) : QStringLiteral("—"))
                  << " · " << r.outcome << (r.via.isEmpty() ? QString() : QStringLiteral(" (") + r.via + QLatin1Char(')')) << "\n";
        }
    }
    out() << "  atualizado: " << fmtTime(s.updatedAtMs) << "\n"
          << "  dados: " << dir << "\n";
}

int cmdOrchStatus(QStringList args)
{
    const bool json = takeFlag(args, QStringLiteral("--json"));
    if (args.size() > 1)
        return usage(1);
    if (args.isEmpty()) {
        const QString root = zabot::orchestrator::runsRoot();
        const QStringList ids = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
        bool any = false;
        for (const QString &id : ids) {
            const auto s = zabot::orchestrator::OrchestratorStore::loadState(root + QLatin1Char('/') + id);
            if (!s)
                continue;
            any = true;
            printOrchState(root + QLatin1Char('/') + id, *s);
        }
        if (!any)
            out() << "Nenhum run em " << root << ".\n";
        return 0;
    }
    const QString dir = orchRunDirFor(args.first());
    const auto s = zabot::orchestrator::OrchestratorStore::loadState(dir);
    if (!s) {
        err() << "Run " << args.first() << " não encontrado.\n";
        return 1;
    }
    if (json) {
        QJsonObject o = zabot::runs::liveStatus(dir, s->toJson());
        o.insert("active_pid", double(activePid(dir)));
        out() << QJsonDocument(o).toJson(QJsonDocument::Indented);
        return 0;
    }
    printOrchState(dir, *s);
    return 0;
}

int cmdOrchList()
{
    const QString root = zabot::orchestrator::runsRoot();
    const QStringList ids = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
    for (const QString &id : ids) {
        const auto s = zabot::orchestrator::OrchestratorStore::loadState(root + QLatin1Char('/') + id);
        if (!s)
            continue;
        const qint64 pid = activePid(root + QLatin1Char('/') + id);
        out() << id << "\t" << s->status << (pid != 0 ? QStringLiteral("*") : QString())
              << "\ttarefas " << s->graph.value("tasks").toArray().size() << "\t" << fmtTime(s->updatedAtMs) << "\n";
    }
    return 0;
}

int cmdOrchClean(QStringList args)
{
    const bool all = takeFlag(args, QStringLiteral("--all"));
    if (args.size() != 1)
        return usage(1);
    const QString dir = orchRunDirFor(args.first());
    const auto s = zabot::orchestrator::OrchestratorStore::loadState(dir);
    if (!s) {
        err() << "Run " << args.first() << " não encontrado.\n";
        return 1;
    }
    if (activePid(dir) != 0) {
        err() << "O run " << args.first() << " está ativo; pare-o antes (zabotctl run stop).\n";
        return 1;
    }
    const QString repo = s->repoRoot;
    if (!repo.isEmpty() && QFileInfo(repo).isDir()) {
        if (!retireFolders(s->runId, subfolders(dir + QStringLiteral("/workspaces")) << dir + QStringLiteral("/integration")))
            return 1;
        gitSync(repo, { QStringLiteral("worktree"), QStringLiteral("prune") });
        QString refs;
        gitSync(repo, { QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)"),
                        QStringLiteral("refs/heads/zabot/run/%1/").arg(s->runId), // runs of before ADR-0023
                        QStringLiteral("refs/zabot/cp/%1/").arg(s->runId),
                        QStringLiteral("refs/zabot/run/%1/").arg(s->runId) }, &refs);
        for (const QString &ref : refs.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            if (ref == s->targetRef && !all)
                continue;
            if (!all && ref.contains(QStringLiteral("/cp/")))
                continue; // the files of one turn: small, and the branch of the task is what the owner looks for
            if (!all && gitSync(repo, { QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), ref, s->targetRef }) != 0) {
                out() << "Mantido " << ref << ": tem trabalho que não entrou no resultado (use --all para apagar também).\n";
                continue;
            }
            gitSync(repo, { QStringLiteral("update-ref"), QStringLiteral("-d"), ref });
        }
    }
    QDir().rmdir(dir + QStringLiteral("/workspaces"));
    if (all) {
        QDir(dir).removeRecursively();
        out() << "Run " << args.first() << " removido, inclusive a referência do resultado.\n";
    } else {
        out() << "Pastas temporárias removidas. O resultado continua em " << s->targetRef << ".\n";
    }
    return 0;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("zabotctl"));
    QStringList args = QCoreApplication::arguments().mid(1);
    zabot::i18n::Translator::setLanguage(zabot::i18n::Translator::detectFromEnvironment());
    const QString langOpt = optionValue(args, QStringLiteral("--lang"));
    if (!langOpt.isEmpty() && !zabot::i18n::Translator::setLanguageCode(langOpt)) {
        err() << zabot::i18n::tr("cli.invalid_lang", { langOpt }) << "\n";
        err().flush();
        return 2;
    }
    if (args.isEmpty() || args.first() == QLatin1String("-h") || args.first() == QLatin1String("--help"))
        return usage(args.isEmpty() ? 1 : 0);

    const QString top = args.first();
    if (top == QLatin1String("catalog") || top == QLatin1String("auto")) {
        QStringList rest = args.mid(1);
        const int code = (top == QLatin1String("catalog"))
            ? zabot::ctl::runCatalogCommand(rest)
            : zabot::ctl::runAutoCommand(rest);
        out().flush();
        err().flush();
        return code;
    }
    if (top == QLatin1String("daemon") || top == QLatin1String("audit") ||
        top == QLatin1String("backup") || top == QLatin1String("restore") ||
        top == QLatin1String("import-legacy") || top == QLatin1String("policy") ||
        top == QLatin1String("secret") || top == QLatin1String("sandbox-test") ||
        top == QLatin1String("scm")) {
        QStringList rest = args.mid(1);
        int code = 1;
        if (top == QLatin1String("daemon")) code = zabot::ctl::runDaemonCommand(rest);
        else if (top == QLatin1String("audit")) code = zabot::ctl::runAuditCommand(rest);
        else if (top == QLatin1String("backup")) code = zabot::ctl::runBackupCommand(rest);
        else if (top == QLatin1String("restore")) code = zabot::ctl::runRestoreCommand(rest);
        else if (top == QLatin1String("import-legacy")) code = zabot::ctl::runImportLegacyCommand(rest);
        else if (top == QLatin1String("policy")) code = zabot::ctl::runPolicyCommand(rest);
        else if (top == QLatin1String("secret")) code = zabot::ctl::runSecretCommand(rest);
        else if (top == QLatin1String("sandbox-test")) code = zabot::ctl::runSandboxTestCommand(rest);
        else if (top == QLatin1String("scm")) code = zabot::ctl::runScmCommand(rest);
        out().flush();
        err().flush();
        return code;
    }
    if (top == QLatin1String("gh-bridge"))
        return zabot::ctl::runGhBridge(args.mid(1));
    if (top == QLatin1String("keyring-exec"))
        return zabot::ctl::runKeyringExec(args.mid(1));
    static const QStringList devGroups{ QStringLiteral("project"), QStringLiteral("session"), QStringLiteral("team"), QStringLiteral("space"),
                                        QStringLiteral("memory"), QStringLiteral("disk"), QStringLiteral("dev") };
    if (devGroups.contains(top))
        return zabot::ctl::runDevCommand(top, args.mid(1));
    if (top == QLatin1String("hub-bridge")) {
        QStringList rest = args.mid(1);
        const QString sock = optionValue(rest, QStringLiteral("--socket"));
        if (!rest.isEmpty() || sock.isEmpty())
            return usage(1);
        return zabot::ctl::runHubBridge(sock);
    }

    QString dataErr;
    if (dataRoot(&dataErr).isEmpty()) {
        err() << dataErr << "\n";
        return 2;
    }

    if (top == QLatin1String("acp")) {
        QStringList rest = args.mid(1);
        const bool accept = takeFlag(rest, QStringLiteral("--accept-unsandboxed"));
        const QString cfgPath = optionValue(rest, QStringLiteral("--config"));
        if (!rest.isEmpty())
            return usage(1);
        return zabot::ctl::runAcpServer(cfgPath, accept);
    }

    if (top == QLatin1String("research")) {
        const int code = zabot::ctl::runResearchCommand(args.mid(1));
        out().flush();
        err().flush();
        return code;
    }

    if (top == QLatin1String("run") || top == QLatin1String("rsi")) {
        if (args.size() < 2)
            return usage(1);
        const bool rsiMode = (top == QLatin1String("rsi"));
        const QString sub = args.at(1);
        QStringList rest = args.mid(2);
        int code = 1;
        if (sub == QLatin1String("start")) code = cmdOrchStart(rest, rsiMode);
        else if (sub == QLatin1String("resume")) code = cmdOrchResume(rest);
        else if (sub == "stop" || sub == "pause") code = cmdOrchStop(rest);
        else if (sub == QLatin1String("status")) code = cmdOrchStatus(rest);
        else if (sub == QLatin1String("list")) code = cmdOrchList();
        else if (sub == QLatin1String("clean")) code = cmdOrchClean(rest);
        else code = usage(1);
        out().flush();
        err().flush();
        return code;
    }

    if (top != QLatin1String("goal") || args.size() < 2)
        return usage(1);
    const QString sub = args.at(1);
    args = args.mid(2);
    int code = 1;
    if (sub == QLatin1String("validate"))
        code = cmdValidate(args);
    else if (sub == QLatin1String("run"))
        code = cmdRun(args);
    else if (sub == QLatin1String("resume"))
        code = cmdResume(args);
    else if (sub == "stop" || sub == "pause")
        code = cmdStop(args);
    else if (sub == QLatin1String("status"))
        code = cmdStatus(args);
    else if (sub == QLatin1String("list"))
        code = cmdList();
    else if (sub == QLatin1String("clean"))
        code = cmdClean(args);
    else
        code = usage(1);
    out().flush();
    err().flush();
    return code;
}
