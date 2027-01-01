#include "../goals/RunSupport.h"
#include "OrchestratorEngine.h"

#include "../goals/Git.h"
#include "../goals/GoalControl.h"
#include "../goals/ProcessTask.h"
#include "../goals/RunStore.h"
#include "../goals/Sandbox.h"
#include "../util/Async.h"
#include "../util/Command.h"
#include "../workspace/Cleanup.h"
#include "../workspace/FolderSync.h"
#include "../workspace/WorkspaceManager.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLibraryInfo>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QThread>
#include <QUuid>

#include <algorithm>
#include <cmath>

namespace zabot::orchestrator {

namespace {

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

QString slugify(const QString &s)
{
    QString out = s.toLower();
    out.replace(QRegularExpression(QStringLiteral("[^a-z0-9-]+")), QStringLiteral("-"));
    out.replace(QRegularExpression(QStringLiteral("-+")), QStringLiteral("-"));
    while (out.startsWith(QLatin1Char('-'))) out.remove(0, 1);
    while (out.endsWith(QLatin1Char('-'))) out.chop(1);
    return out.isEmpty() ? QStringLiteral("run") : out.left(32);
}

QString tailText(const QString &s, int maxChars)
{
    return s.size() <= maxChars ? s : (QStringLiteral("...(truncado)\n") + s.right(maxChars));
}

QString readFileText(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

} // namespace

QString OrchestratorEngine::newRunId(const QString &name)
{
    const QString ts = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString rand = QUuid::createUuid().toString(QUuid::WithoutBraces).left(6);
    return QStringLiteral("%1-%2-%3").arg(slugify(name), ts, rand);
}

OrchestratorEngine::OrchestratorEngine(OrchestratorConfig cfg, Options opts, QObject *parent)
    : QObject(parent)
    , m_cfg(std::move(cfg))
    , m_opts(std::move(opts))
    , m_pool(m_opts.sharedPool ? *m_opts.sharedPool : m_ownedPool)
{
    if (!m_opts.goalOverride.isEmpty())
        m_cfg.goal = m_opts.goalOverride;
    m_waveWatchdog.setSingleShot(true);
    m_waveWatchdog.setTimerType(Qt::PreciseTimer);
    connect(&m_waveWatchdog, &QTimer::timeout, this, [this]() {
        requestStop(QStringLiteral("Tempo limite da onda atingido."), "stopped");
    });
    m_cooldownTimer.setSingleShot(true);
    connect(&m_cooldownTimer, &QTimer::timeout, this, [this]() {
        if (m_finished || m_stopRequested)
            return;
        if (!m_pendingOrchPrompt.isEmpty() && !m_orchBusy) {
            const QString p = std::exchange(m_pendingOrchPrompt, {});
            startOrchestratorTurn(p);
            return;
        }
        scheduleReadyTasks();
    });
    m_wavePauseTimer.setSingleShot(true);
    connect(&m_wavePauseTimer, &QTimer::timeout, this, [this]() {
        if (m_finished || m_stopRequested || m_orchBusy)
            return;
        startOrchestratorTurn(wakeupOrchestratorPrompt());
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this]() {
        onControlChanged();
        retrySlotWaiters();
    });
    m_slotTimer.setSingleShot(true); // only for a slot whose holder died: a release changes the watched folder
    connect(&m_slotTimer, &QTimer::timeout, this, &OrchestratorEngine::retrySlotWaiters);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this]() { onControlChanged(); });

    m_router.setProfiles(m_cfg.profiles);
    m_router.setAutoConfig(m_cfg.autoConfig);
    for (auto bit = m_cfg.billingOverrides.constBegin(); bit != m_cfg.billingOverrides.constEnd(); ++bit)
        m_router.scoringEngine().setBillingOverride(bit.key(), bit.value());
    {
        router::ModelCatalog cat;
        const QString userCat = router::ModelCatalog::defaultUserCatalogPath();
        const QString bundledCat = router::ModelCatalog::bundledCatalogPath();
        if (!m_cfg.autoCatalogPath.isEmpty() && QFileInfo::exists(m_cfg.autoCatalogPath))
            cat.loadFromFile(m_cfg.autoCatalogPath);
        else if (!userCat.isEmpty() && QFileInfo::exists(userCat))
            cat.loadFromFile(userCat);
        else if (!bundledCat.isEmpty())
            cat.loadFromFile(bundledCat);
        m_router.scoringEngine().setCatalog(cat);
    }
    for (auto it = m_cfg.roleOrder.begin(); it != m_cfg.roleOrder.end(); ++it)
        m_router.setRoleOrder(it.key(), it.value(), m_cfg.roleStrategy.value(it.key(), router::Strategy::Rotate));

    m_pool.setMaxWarm(m_cfg.rsi.enabled
            ? qMax(m_cfg.maxWarmSessions, qMax(m_cfg.maxConcurrent + 2, int(m_cfg.profiles.size()) + 2))
            : m_cfg.maxWarmSessions);
    m_pool.setIdleTtlMs(qint64(m_cfg.idleTtlS) * 1000);

    connect(&m_pool, &pool::AgentPool::turnMeasured, this, [this](const QString &profileId, const QJsonObject &metrics) {
        for (const auto &p : std::as_const(m_cfg.profiles)) {
            if (p.profile.id == profileId) {
                emit turnMeasured(p.profile.agent, p.account, metrics);
                return;
            }
        }
    });
    connect(&m_pool, &pool::AgentPool::sessionOpened, this, [this](const QString &key, const QString &profileId, bool resumed) {
        m_router.setWarm(profileId, true);
        event(QStringLiteral("execution.session_opened"), QStringLiteral("session:%1").arg(key),
              QJsonObject{ { "session_id", key }, { "agent_id", profileId }, { "resumed", resumed } });
    });
    connect(&m_pool, &pool::AgentPool::sessionClosed, this, [this](const QString &key, const QString &reason) {
        event(QStringLiteral("execution.session_closed"), QStringLiteral("session:%1").arg(key),
              QJsonObject{ { "session_id", key }, { "reason", reason } });
        if (key.startsWith(QLatin1String("slot-"))) {
            bool ok = false;
            const int num = key.section(QLatin1Char('|'), 0, 0).mid(5).toInt(&ok);
            if (ok && m_idleWarmSlots.contains(num)) {
                workspace::Slot sl = m_idleWarmSlots.take(num);
                util::runInWorker(this, [sl]() {
                    workspace::releaseSlot(sl, QString());
                    return 0;
                }, [this](int) { retrySlotWaiters(); });
            }
        }
    });
    connect(&m_bus, &bus::AgentBus::messageSent, this, [this](const bus::Envelope &env) {
        event(QStringLiteral("agents.message_sent"), QStringLiteral("run:%1").arg(m_state.runId),
              QJsonObject{ { "message_id", env.id }, { "from", env.from }, { "to", env.to }, { "kind", env.kind } });
    });
    connect(&m_bus, &bus::AgentBus::messageDelivered, this, [this](const bus::Envelope &env, bool warm, qint64 latencyUs) {
        ++m_state.handoffs;
        if (warm)
            ++m_state.warmHandoffs;
        event(QStringLiteral("agents.message_delivered"), QStringLiteral("run:%1").arg(m_state.runId),
              QJsonObject{ { "message_id", env.id }, { "to_principal", env.to }, { "warm", warm },
                           { "latency_us", double(latencyUs) } });
    });
    connect(&m_hub, &hub::HubServer::toolCalled, this, [this](const QString &pid, const QString &name, bool ok, qint64 us) {
        event(QStringLiteral("hub.tool_called"), QStringLiteral("session:%1").arg(pid),
              QJsonObject{ { "session_id", pid }, { "tool", name }, { "ok", ok }, { "duration_us", double(us) } });
    });
    connect(&m_hub, &hub::HubServer::policyDenied, this, [this](const QString &pid, const QString &name, const QString &reason) {
        event(QStringLiteral("policy.denied"), QStringLiteral("session:%1").arg(pid),
              QJsonObject{ { "principal_id", pid }, { "tool", name }, { "reason", reason } });
    });
    connect(&m_hub, &hub::HubServer::toolPinViolation, this, [this](const QString &server, const QString &name, const QString &reason) {
        event(QStringLiteral("policy.tool_definition_changed"), QStringLiteral("policy"),
              QJsonObject{ { "server", server }, { "tool", name }, { "reason", reason } });
    });
    m_hub.setHandler([this](const hub::Principal &p, const QString &name, const QJsonObject &args, hub::ToolReply reply) {
        handleHubTool(p, name, args, std::move(reply));
    });
}

OrchestratorEngine::~OrchestratorEngine()
{
    for (Waiter &w : m_waiters) {
        if (w.timer) {
            w.timer->stop();
            delete w.timer;
        }
    }
    m_waiters.clear();
    if (m_opts.sharedPool) {
        m_pool.evictPrefix(QStringLiteral("orch|"));
        m_pool.clearIdleCallbacks();
    } else {
        m_pool.shutdownAll();
    }
    m_hub.stop();
}

bool OrchestratorEngine::start(QString *error)
{
    QString dataErr;
    if (goals::dataRoot(&dataErr).isEmpty()) {
        if (error) *error = dataErr;
        return false;
    }
    if (m_cfg.profiles.isEmpty()) {
        if (error) *error = QStringLiteral("Nenhum perfil de agente nativo configurado.");
        return false;
    }
    if (!m_opts.conversation && m_cfg.goal.trimmed().isEmpty()) {
        if (error) *error = QStringLiteral("A meta (goal) está vazia.");
        return false;
    }
    const QString root = m_opts.runsFolder.isEmpty() ? runsRoot() : m_opts.runsFolder;
    QDir().mkpath(root);
    if (m_opts.slotsFolder.isEmpty())
        m_opts.slotsFolder = goals::dataRoot() + QStringLiteral("/workspaces");
    if (!m_opts.conversation)
        m_opts.maxSlots = qMax(m_opts.maxSlots, qMax(2, m_cfg.maxConcurrent));
    const QString runId = m_opts.runId.isEmpty() ? newRunId(m_cfg.name) : m_opts.runId;
    m_runDir = root + QLatin1Char('/') + runId;
    m_integrationDir = m_opts.conversation ? m_opts.folder : m_runDir + QStringLiteral("/integration");
    if (m_opts.refPrefix.isEmpty())
        m_opts.refPrefix = QStringLiteral("refs/zabot/run/%1").arg(runId);
    m_agentSessions = m_opts.resumeSessions;
    if (!runs::validId(runId) || QFileInfo(m_runDir).isSymLink()) {
        if (error) *error = QStringLiteral("Identificador de run inválido.");
        return false;
    }
    QDir().mkpath(m_runDir + QStringLiteral("/control"));
    QDir().mkpath(m_runDir + QStringLiteral("/logs"));

    m_lock = std::make_unique<QLockFile>(m_runDir + QStringLiteral("/run.lock"));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0)) {
        if (error) *error = QStringLiteral("Outro processo já está executando o run %1.").arg(runId);
        return false;
    }

    if (!m_opts.resume && !m_opts.conversation && QFileInfo::exists(m_runDir + "/run.json")) {
        if (error) *error = QStringLiteral("Run existente. Use resume.");
        return false;
    }
    if (runs::redactFields(m_opts.configSnapshot) != m_opts.configSnapshot) {
        if (error) *error = QStringLiteral("Remova as credenciais da configuração. Use o ambiente do processo.");
        return false;
    }
    if (!m_opts.configSnapshot.isEmpty() && !runs::writeJson(m_runDir + "/config.json", m_opts.configSnapshot)) {
        if (error) *error = QStringLiteral("Falha ao salvar a configuração.");
        return false;
    }

    if (m_opts.resume) {
        const auto loaded = OrchestratorStore::loadState(m_runDir);
        if (!loaded) {
            if (error) *error = QStringLiteral("Run %1 não encontrado em %2.").arg(runId, m_runDir);
            return false;
        }
        m_store = std::make_unique<OrchestratorStore>(m_runDir);
        if (loaded->runId != runId || loaded->targetRef != m_opts.refPrefix + "/head"
            || loaded->status == "goal_met" || !m_store->recover()) {
            if (error) *error = QStringLiteral("Run concluído ou checkpoint inválido.");
            return false;
        }
        m_state = *loaded;
        ++m_state.bootEpoch;
        m_state.status = QStringLiteral("running");
        m_state.stopReason.clear();
        m_graph.fromJson(m_state.graph);
        m_router.restoreHealthSnapshot(m_state.health);
        const QStringList interrupted = m_graph.markInterruptedFromOldEpoch(m_state.bootEpoch);
        m_graph.requeueInterrupted();
        for (const QString &tid : interrupted) {
            event(QStringLiteral("orchestration.task_interrupted"), QStringLiteral("task:%1").arg(tid),
                  QJsonObject{ { "task_id", tid }, { "old_epoch", double(m_state.bootEpoch - 1) } });
        }
    } else {
        QDir().mkpath(m_runDir);
        m_state.runId = runId;
        m_state.configPath = m_cfg.configPath;
        m_state.goal = m_cfg.goal;
        m_state.baseRef = m_cfg.baseRef;
        m_state.targetRef = m_opts.refPrefix + QStringLiteral("/head");
        m_state.status = QStringLiteral("running");
        m_state.bootEpoch = 1;
        m_state.createdAtMs = nowMs();
        m_state.updatedAtMs = m_state.createdAtMs;
        m_store = std::make_unique<OrchestratorStore>(m_runDir);
    }

    QString hubErr;
    const QString sockPath = m_opts.sharedHubSocketPath.isEmpty()
            ? (m_runDir + QStringLiteral("/hub.sock"))
            : m_opts.sharedHubSocketPath;
    if (!m_hub.start(sockPath, true, &hubErr)) {
        if (error) *error = hubErr;
        return false;
    }

    m_orchPrincipal = m_hub.createPrincipal(QStringLiteral("principal:orchestrator"), QString(),
                                            QStringLiteral("orchestrator"), 0, scopesFor(QStringLiteral("orchestrator")));
    m_bus.registerRecipient(m_orchPrincipal.principalId, false, [this](const bus::Envelope &env, bool) {
        if (m_finished || m_stopRequested)
            return;
        if (!m_orchBusy) {
            m_lastWaveNote += QStringLiteral("\n[Mensagem de %1 (%2)]: %3\n").arg(env.from, env.kind, env.body);
            maybeWakeOrchestrator();
        } else {
            m_lastWaveNote += QStringLiteral("\n[Mensagem de %1 (%2)]: %3\n").arg(env.from, env.kind, env.body);
            m_needWakeup = true;
        }
    });

    m_watcher.addPath(m_runDir + QStringLiteral("/control"));
    const QString stopFile = m_runDir + QStringLiteral("/control/stop");
    if (QFileInfo::exists(stopFile))
        QFile::remove(stopFile);

    m_retryingOrch = m_opts.resume;
    m_state.deadlineMs = runs::deadline(m_state.createdAtMs, m_cfg.maxHours);
    if (!m_opts.conversation) {
        persist();
        runs::heartbeat(m_heartbeat, m_runDir);
    }
    runs::armDeadline(m_deadlineTimer, m_state.deadlineMs, [this]() {
        requestStop(QStringLiteral("Limite de horas atingido."), "limit_reached");
    });
    if (m_finished || m_storageFailed)
        return true;

    if (m_opts.sharedIdleSlots && !m_opts.sharedIdleSlots->isEmpty()) {
        for (auto it = m_opts.sharedIdleSlots->begin(); it != m_opts.sharedIdleSlots->end(); ++it)
            m_idleWarmSlots.insert(it.key(), it.value());
        m_opts.sharedIdleSlots->clear();
    }

    QTimer::singleShot(0, this, [this]() { prepare(); });
    return true;
}

void OrchestratorEngine::prepare()
{
    if (m_opts.conversation) {
        util::runInWorker(this, [folder = m_opts.folder]() {
            return util::git(folder, { QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel"), QStringLiteral("HEAD") });
        }, [this](const util::CommandResult &r) {
            if (m_finished)
                return;
            if (!r.ok()) {
                finishRun(QStringLiteral("failed"), QStringLiteral("A pasta da sessão não está disponível: %1").arg(r.failure()), ExitSetupFailed);
                return;
            }
            m_state.repoRoot = r.text().section(QLatin1Char('\n'), 0, 0);
            m_state.targetRev = r.text().section(QLatin1Char('\n'), 1, 1);
            event(QStringLiteral("orchestration.run_started"), QStringLiteral("run:%1").arg(m_state.runId),
                  QJsonObject{ { "run_id", m_state.runId }, { "project_id", m_state.repoRoot }, { "title", m_cfg.name }, { "origin", "dev" } });
            persist();
            m_ready = true;
            emit ready();
            settleConversation();
        });
        return;
    }
    workspace::WorktreeManager::resolveRepo(this, m_cfg.projectPath,
                                            [this](bool ok, const QString &repoRoot, const QString &headRev, const QString &err) {
        if (!ok) {
            finishRun(QStringLiteral("failed"), err, ExitSetupFailed);
            return;
        }
        if (m_opts.resume && !m_state.repoRoot.isEmpty() && m_state.repoRoot != repoRoot) {
            finishRun("failed", QStringLiteral("O repositório mudou."), ExitSetupFailed);
            return;
        }
        m_state.repoRoot = repoRoot;
        const QString rel = QDir(repoRoot).relativeFilePath(m_cfg.projectPath);
        m_state.projectRel = (rel == QLatin1String(".")) ? QString() : rel;

        auto afterBase = [this](const QString &baseCommit) {
            const auto expected = m_state.targetRev;
            if (m_state.pendingRef.value("rollback").toBool())
                m_state.targetRev = m_state.bestRev;
            if (m_state.targetRev.isEmpty()) {
                m_state.targetRev = baseCommit;
                m_state.pendingRef = {{"initial", true}};
                persist();
                if (m_storageFailed)
                    return;
            }
            goals::git::run(this, m_state.repoRoot,
                            { QStringLiteral("update-ref"), m_state.targetRef, m_state.targetRev, expected },
                            [this](const goals::ProcessResult &ru) {
                if (!ru.ok()) {
                    finishRun(QStringLiteral("failed"),
                              QStringLiteral("Falha ao criar a referência de integração: %1").arg(QString::fromUtf8(ru.output).trimmed()),
                              ExitSetupFailed);
                    return;
                }
                m_state.pendingRef = {};
                ensureIntegrationCheckout([this](bool cok, const QString &cerr) {
                    if (!cok) {
                        finishRun(QStringLiteral("failed"), cerr, ExitSetupFailed);
                        return;
                    }
                    event(m_opts.resume ? QStringLiteral("orchestration.run_resumed") : QStringLiteral("orchestration.run_started"),
                          QStringLiteral("run:%1").arg(m_state.runId),
                          QJsonObject{ { "run_id", m_state.runId }, { "project_id", m_state.repoRoot },
                                       { "title", m_cfg.name }, { "origin", m_opts.resume ? "resume" : "orchestrator" } });
                    persist();
                    say(QStringLiteral("Run %1 pronto em %2 (base %3).")
                                .arg(m_state.runId, m_state.targetRef, m_state.targetRev.left(12)));
                    if (m_state.bestRev.isEmpty())
                        m_state.bestRev = m_state.targetRev;
                    if (m_cfg.rsi.enabled && !m_cfg.metricCommand.isEmpty() && !m_state.baselineMetric.has_value()) {
                        if (m_opts.precomputedBaselineMetric.has_value()
                            && !m_opts.precomputedBaselineRev.isEmpty()
                            && m_opts.precomputedBaselineRev == m_state.targetRev) {
                            const double val = *m_opts.precomputedBaselineMetric;
                            m_state.baselineMetric = val;
                            m_state.bestMetric = val;
                            m_state.bestRev = m_state.targetRev;
                            RsiRecord rec;
                            rec.wave = 0;
                            rec.rev = m_state.bestRev;
                            rec.metric = val;
                            rec.bestAfter = val;
                            rec.outcome = QStringLiteral("baseline");
                            rec.timestampMs = nowMs();
                            recordRsiEvent(rec);
                            event(QStringLiteral("orchestration.rsi_baseline_measured"),
                                  QStringLiteral("run:%1").arg(m_state.runId),
                                  QJsonObject{ { "commit", m_state.bestRev }, { "metric", val },
                                               { "samples", 0 }, { "cached", true } });
                            persist();
                            say(QStringLiteral("Baseline em cache em %1: %2 (alvo: %3).")
                                        .arg(m_state.bestRev.left(12))
                                        .arg(val, 0, 'g', 10)
                                        .arg(m_cfg.metricTarget ? QString::number(*m_cfg.metricTarget, 'g', 10) : QStringLiteral("—")));
                            if (m_cfg.rsi.stopOnGoal && hitsMetricTarget(val)) {
                                event(QStringLiteral("orchestration.rsi_goal_met"),
                                      QStringLiteral("run:%1").arg(m_state.runId),
                                      QJsonObject{ { "wave", 0 }, { "commit", m_state.bestRev }, { "metric", val } });
                                finishRun(QStringLiteral("goal_met"),
                                          QStringLiteral("Meta já atingida na baseline (%1 vs alvo %2).")
                                                  .arg(val, 0, 'g', 10).arg(*m_cfg.metricTarget, 0, 'g', 10),
                                          ExitCompleted);
                                return;
                            }
                            startOrchestratorTurn(initialOrchestratorPrompt());
                            return;
                        }
                        m_rsiBaselineRunning = true;
                        say(QStringLiteral("Medindo baseline em %1 (%2 amostra(s))...")
                                    .arg(m_state.targetRev.left(12)).arg(m_cfg.rsi.samples));
                        runMetricSamples(m_integrationDir, m_cfg.rsi.samples, QStringLiteral("baseline"),
                                         [this](bool ok, std::optional<double> val, const QList<double> &, const QString &err) {
                            m_rsiBaselineRunning = false;
                            if (m_finished || m_stopRequested)
                                return;
                            if (!ok || !val) {
                                if (m_cfg.rsi.baselineRequired) {
                                    finishRun(QStringLiteral("failed"),
                                              QStringLiteral("Falha ao medir baseline: %1").arg(err),
                                              ExitSetupFailed);
                                    return;
                                }
                                say(QStringLiteral("Aviso: falha ao medir baseline (%1); continuando.").arg(err));
                                startOrchestratorTurn(initialOrchestratorPrompt());
                                return;
                            }
                            m_state.baselineMetric = *val;
                            m_state.bestMetric = *val;
                            m_state.bestRev = m_state.targetRev;
                            RsiRecord rec;
                            rec.wave = 0;
                            rec.rev = m_state.bestRev;
                            rec.metric = *val;
                            rec.bestAfter = *val;
                            rec.outcome = QStringLiteral("baseline");
                            rec.timestampMs = nowMs();
                            recordRsiEvent(rec);
                            event(QStringLiteral("orchestration.rsi_baseline_measured"),
                                  QStringLiteral("run:%1").arg(m_state.runId),
                                  QJsonObject{ { "commit", m_state.bestRev }, { "metric", *val },
                                               { "samples", m_cfg.rsi.samples } });
                            persist();
                            say(QStringLiteral("Baseline medida em %1: %2 (alvo: %3).")
                                        .arg(m_state.bestRev.left(12))
                                        .arg(*val, 0, 'g', 10)
                                        .arg(m_cfg.metricTarget ? QString::number(*m_cfg.metricTarget, 'g', 10) : QStringLiteral("—")));
                            if (m_cfg.rsi.stopOnGoal && hitsMetricTarget(*val)) {
                                event(QStringLiteral("orchestration.rsi_goal_met"),
                                      QStringLiteral("run:%1").arg(m_state.runId),
                                      QJsonObject{ { "wave", 0 }, { "commit", m_state.bestRev }, { "metric", *val } });
                                finishRun(QStringLiteral("goal_met"),
                                          QStringLiteral("Meta já atingida na baseline (%1 vs alvo %2).")
                                                  .arg(*val, 0, 'g', 10).arg(*m_cfg.metricTarget, 0, 'g', 10),
                                          ExitCompleted);
                                return;
                            }
                            startOrchestratorTurn(initialOrchestratorPrompt());
                        });
                        return;
                    }
                    if (m_opts.resume && m_cfg.rsi.enabled) {
                        if (m_cfg.rsi.stopOnGoal && m_state.bestMetric && hitsMetricTarget(*m_state.bestMetric)) {
                            finishRun("goal_met", QStringLiteral("Meta já atingida."), ExitCompleted);
                            return;
                        }
                        if (m_cfg.rsi.maxWaves > 0 && m_state.rsiWave >= m_cfg.rsi.maxWaves) {
                            finishRun("limit_reached", QStringLiteral("Limite de ondas atingido."), ExitLimit);
                            return;
                        }
                    }
                    if (m_opts.resume)
                        scheduleReadyTasks();
                    startOrchestratorTurn(initialOrchestratorPrompt());
                });
            });
        };

        if (m_opts.resume && !m_state.targetRev.isEmpty()) {
            // A crash between the Git CAS and the next checkpoint must never rewind a ref.
            goals::git::run(this, repoRoot, {"rev-parse", "--verify", m_state.targetRef},
                            [this, afterBase](const goals::ProcessResult &result) {
                const auto actual = QString::fromUtf8(result.output).trimmed();
                const auto pending = m_state.pendingRef;
                if (!result.ok() && pending.value("initial").toBool()) {
                    const auto base = m_state.targetRev;
                    m_state.targetRev.clear();
                    afterBase(base);
                    return;
                }
                if (!result.ok() || (actual != m_state.targetRev && actual != pending.value("commit").toString())) {
                    finishRun("failed", QStringLiteral("A referência divergiu do checkpoint."), ExitSetupFailed);
                    return;
                }
                if (pending.value("rollback").toBool()) {
                    if (pending.value("commit").toString() != m_state.bestRev) {
                        finishRun("failed", QStringLiteral("Reversão inválida no checkpoint."), ExitSetupFailed);
                        return;
                    }
                    if (actual == m_state.targetRev) {
                        afterBase(m_state.bestRev);
                        return;
                    }
                    m_state.targetRev = actual;
                } else if (actual != m_state.targetRev) {
                    auto *task = m_graph.find(pending.value("task_id").toString());
                    if (!task || !pending.value("metric").isDouble()) {
                        finishRun("failed", QStringLiteral("Checkpoint de integração inválido."), ExitSetupFailed);
                        return;
                    }
                    task->metricOutcome = "kept";
                    task->metric = m_state.bestMetric = pending.value("metric").toDouble();
                    task->mergedCommit = task->headCommit = m_state.targetRev = m_state.bestRev = actual;
                    RsiRecord rec;
                    rec.taskId = task->taskId;
                    rec.wave = task->wave;
                    rec.rev = actual;
                    rec.metric = rec.bestAfter = task->metric;
                    rec.outcome = "kept";
                    rec.via = "recovered";
                    ++m_state.rsiKept;
                    recordRsiEvent(rec);
                    event("orchestration.rsi_candidate_evaluated", "task:" + task->taskId, pending);
                }
                m_state.pendingRef = {};
                for (const auto &t : m_graph.allTasks()) {
                    if (t.metricOutcome == "kept" && !t.mergedCommit.isEmpty() && !t.isTerminal()) {
                        auto *task = m_graph.find(t.taskId);
                        task->status = task->substatus = "completed";
                    }
                }
                persist();
                afterBase(m_state.targetRev);
            });
        } else {
            goals::git::run(this, repoRoot, { QStringLiteral("rev-parse"), m_cfg.baseRef },
                            [headRev, afterBase](const goals::ProcessResult &rb) {
                afterBase(rb.ok() ? QString::fromUtf8(rb.output).trimmed() : headRev);
            });
        }
    });
}

void OrchestratorEngine::ensureIntegrationCheckout(std::function<void(bool, const QString &)> done)
{
    if (QFileInfo::exists(m_integrationDir + QStringLiteral("/.git"))) {
        updateIntegrationCheckout(m_state.targetRev, std::move(done));
        return;
    }
    QDir().mkpath(QFileInfo(m_integrationDir).absolutePath());
    goals::git::run(this, m_state.repoRoot,
                    { QStringLiteral("worktree"), QStringLiteral("add"), QStringLiteral("--detach"),
                      m_integrationDir, m_state.targetRev },
                    [done](const goals::ProcessResult &r) {
        done(r.ok(), r.ok() ? QString() : QStringLiteral("Falha ao criar checkout de integração: %1")
                                                  .arg(QString::fromUtf8(r.output).trimmed()));
    });
}

void OrchestratorEngine::updateIntegrationCheckout(const QString &rev, std::function<void(bool, const QString &)> done)
{
    goals::git::sequence(this, m_integrationDir,
                         { { QStringLiteral("reset"), QStringLiteral("--hard"), rev },
                           { QStringLiteral("clean"), QStringLiteral("-fd") } },
                         std::move(done));
}

goals::SandboxPolicy OrchestratorEngine::buildSandbox(const goals::AgentProfile &profile, const QString &cwd,
                                                      bool isCommand, bool readOnly) const
{
    goals::SandboxPolicy pol;
    pol.enabled = m_cfg.sandboxEnabled();
    pol.hideHome = m_cfg.sandbox.hideHome;
    pol.network = isCommand ? m_cfg.sandbox.commandNetwork : m_cfg.sandbox.agentNetwork;
    pol.toolchains = m_cfg.sandbox.toolchains;
    pol.useZabotSandbox = true;
    pol.allowHosts = m_cfg.sandbox.allowHosts;
    pol.failClosedNetwork = m_cfg.sandbox.failClosedNetwork;
    if (!isCommand)
        pol.proxyUrl = m_proxyUrl;
    {
        pol.useSystemdScope = m_cfg.sandbox.useSystemdScope;
        pol.memoryMax = m_cfg.sandbox.memoryMax.isEmpty() ? QStringLiteral("2G") : m_cfg.sandbox.memoryMax;
        pol.cpuWeight = m_cfg.sandbox.cpuWeight;
        pol.tasksMax = m_cfg.sandbox.tasksMax > 0 ? m_cfg.sandbox.tasksMax : 256;
    }
    pol.cwd = cwd;
    for (const QString &r : m_cfg.sandbox.readable)
        pol.readable << r;
    for (const QString &w : m_cfg.sandbox.writable)
        pol.writable << w;
    if (!isCommand) {
        // An agent of another account never sees the login of the computer (ADR-0026).
        if (profile.accountDir.isEmpty()) {
            for (const QString &w : goals::sandbox::agentWritable(profile.agent))
                pol.writable << w;
        } else {
            pol.readable << QStringLiteral("~/.local/share/claude");
        }
        for (const QString &w : profile.sandboxWritable)
            pol.writable << w;
        if (!profile.accountDir.isEmpty())
            pol.writable << profile.accountDir;
        for (const QString &r : goals::sandbox::agentReadable(profile.agent))
            pol.readable << r;
        for (const QString &r : profile.sandboxReadable)
            pol.readable << r;
        for (const QString &m : goals::sandbox::agentMasked(profile.agent))
            pol.masked << m;
        if (!m_hub.socketPath().isEmpty())
            pol.writable << m_hub.socketPath();
        // `zabotctl hub-bridge` runs inside the sandbox: its folder and Qt's must be readable wherever they are installed.
        if (!m_opts.zabotctlPath.isEmpty())
            pol.readable << QFileInfo(m_opts.zabotctlPath).absolutePath() << QLibraryInfo::path(QLibraryInfo::LibrariesPath);
        if (!m_opts.toolsFolder.isEmpty())
            pol.readable << m_opts.toolsFolder;
        pol.readable << m_opts.agentReadable;
        pol.writable << m_opts.agentWritable;
        pol.removedVariables = m_opts.removedVariables;
    }
    if (cwd.isEmpty())
        return pol;
    if (readOnly)
        pol.readable << cwd;
    else
        pol.writable << cwd;
    // Git works for reading (log, diff, blame), but only the engine writes to it: a hook or a setting planted there would
    // run outside the sandbox (INV-08).
    if (!m_state.repoRoot.isEmpty())
        pol.guarded << m_state.repoRoot + QStringLiteral("/.git");
    pol.guarded << cwd + QStringLiteral("/.git");
    if (m_cfg.rsi.enabled && !isCommand && !readOnly) {
        const QString cleanCwd = QDir::cleanPath(cwd);
        for (const QString &rel : std::as_const(m_cfg.rsi.protectedPaths)) {
            QString trimmed = rel.trimmed();
            while (trimmed.endsWith(QLatin1Char('/')))
                trimmed.chop(1);
            if (trimmed.isEmpty() || trimmed == QLatin1String(".git"))
                continue;
            const QString target = QDir::cleanPath(cleanCwd + QLatin1Char('/') + trimmed);
            if ((target == cleanCwd || target.startsWith(cleanCwd + QLatin1Char('/'))) && QFileInfo::exists(target))
                pol.guarded << target;
        }
    }
    return pol;
}

QProcessEnvironment OrchestratorEngine::commandEnv() const
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("ZABOT_RUN_ID"), m_state.runId);
    return env;
}

QStringList OrchestratorEngine::scopesFor(const QString &role) const
{
    QStringList scopes = hub::HubServer::defaultScopesForRole(role);
    scopes << m_opts.extraScopes.value(QStringLiteral("*")) << m_opts.extraScopes.value(role);
    scopes.removeDuplicates();
    return scopes;
}

void OrchestratorEngine::addSessionEnvironment(pool::SessionConfig &sc, const hub::Principal &p) const
{
    if (!sc.profile.env.contains(QStringLiteral("PYTHONDONTWRITEBYTECODE")))
        sc.profile.env.insert(QStringLiteral("PYTHONDONTWRITEBYTECODE"), QStringLiteral("1"));
    for (auto it = m_opts.agentEnv.cbegin(); it != m_opts.agentEnv.cend(); ++it) {
        if (!sc.profile.env.contains(it.key()))
            sc.profile.env.insert(it.key(), it.value());
    }
    if (m_opts.toolsFolder.isEmpty())
        return;
    const QString path = sc.profile.env.value(QStringLiteral("PATH"),
                                              QDir::homePath() + QStringLiteral("/.local/bin:") + qEnvironmentVariable("PATH"));
    sc.profile.env.insert(QStringLiteral("PATH"), m_opts.toolsFolder + QLatin1Char(':') + path);
    sc.profile.env.insert(QStringLiteral("ZABOT_HUB_SOCKET"), m_hub.socketPath());
    sc.profile.env.insert(QStringLiteral("ACP_HUB_TOKEN"), p.token);
    sc.profile.env.insert(QStringLiteral("ZABOT_CTL"), m_opts.zabotctlPath);
}

QString OrchestratorEngine::pickProfile(router::SelectionRequest req) const
{
    QString only;
    if (m_opts.firstChoiceOnly.contains(req.role)) {
        // The owner's order decides. Only a request by name, or a reviewer of another vendor, picks a later one.
        const QStringList order = m_cfg.roleOrder.value(req.role);
        if (order.contains(req.preferredProfile))
            only = req.preferredProfile;
        for (const QString &id : order) {
            const router::ProfileEntry *e = m_router.profile(id);
            if (only.isEmpty() && e && !req.excludeProviders.contains(e->profile.agent) && !req.excludeProfiles.contains(id))
                only = id;
        }
        return only;
    }
    if (m_opts.conversation)
        req.strategy = router::Strategy::Failover;
    return m_router.select(req);
}

QString OrchestratorEngine::orchestratorSystemPrompt() const
{
    if (m_opts.conversation) {
        QString s = QStringLiteral(
                "Você comanda uma sessão de desenvolvimento do Zabot e conversa com o dono do projeto, em português do Brasil.\n"
                "Pasta de trabalho: %1 (%2).\n\n").arg(m_opts.folder, m_opts.readOnly ? QStringLiteral("só leitura")
                                                                                        : QStringLiteral("leitura e escrita"));
        s += m_opts.readOnly
                ? QStringLiteral("Esta sessão é só para ler, explicar, analisar e revisar. Não tente alterar arquivos.\n")
                : QStringLiteral(
                        "- Pedido simples: faça você mesmo, na pasta.\n"
                        "- Pedido grande: divida e delegue com `task_create`, do servidor MCP `hub`. Papéis: `heavy` (mudança grande, "
                        "erro difícil, arquitetura), `implement` (mudança pequena, testes, texto), `review` (lê e critica, nunca edita).\n"
                        "- Quem você chama para escrever trabalha em uma cópia temporária. Quando termina, o Zabot traz o resultado para "
                        "a pasta. Enquanto isso, não edite os mesmos arquivos; espere com `task_wait`.\n"
                        "- Rode os testes do projeto antes de dizer que terminou, e conte o que não foi verificado.\n"
                        "- Não faça commit, branch, push nem worktree: o `.git` é só leitura. Quando o trabalho estiver pronto e o dono "
                        "quiser enviar, chame `deliver`; o Zabot faz o commit, envia ao GitHub, abre o PR, registra a memória e limpa.\n");
        s += QStringLiteral("- Seja direto. O dono vê o seu texto, as ferramentas e as alterações na tela do Zabot.\n\n## Equipe\n");
        for (auto it = m_cfg.roleOrder.cbegin(); it != m_cfg.roleOrder.cend(); ++it) {
            for (const QString &id : it.value()) {
                const router::ProfileEntry *e = m_router.profile(id);
                if (e)
                    s += QStringLiteral("- %1: `%2`%3\n").arg(it.key(), id, e->profile.model.isEmpty() ? QString()
                                                                                                      : QStringLiteral(" (%1)").arg(e->profile.model));
            }
        }
        return m_opts.instructions.isEmpty() ? s : s + QLatin1Char('\n') + m_opts.instructions + QLatin1Char('\n');
    }
    if (m_cfg.rsi.enabled && !m_opts.conversation) {
        const QString dirWord = m_cfg.metricDirection == goals::Direction::Minimize
                ? QStringLiteral("MINIMIZAR") : QStringLiteral("MAXIMIZAR");
        QString s = QStringLiteral(
                "Você é o ORQUESTRADOR RSI (Recursive Self-Improvement) do Zabot.\n"
                "Seu objetivo é otimizar iterativamente o projeto em ondas usando a pool de modelos declarada pelo dono,\n"
                "até atingir a métrica alvo (ou o limite explícito de ondas/tempo).\n\n"
                "Configuração do ciclo RSI:\n"
                "- Métrica: `%1` (%2%3)\n"
                "- Modo de seleção: `%4`\n"
                "- Caminhos protegidos (NUNCA altere): %5\n"
                "- Concorrência máxima: %6 tarefas paralelas por onda\n\n"
                "Protocolo obrigatório:\n"
                "1. Você NÃO edita arquivos e NÃO roda benchmarks, scripts de teste ou experimentos no shell; toda hipótese, implementação e medição vai em `task_create` (`role: \"implement\"`, `\"algorithm\"` ou `\"heavy\"`). Faça no máximo uma leitura rápida do código/placar e dispare as tarefas imediatamente.\n"
                "2. Em cada onda, proponha de 1 até %6 hipóteses concretas e diversas em paralelo (cada tarefa recebe seu próprio workspace isolado; no modo `best_candidate`, cada candidata é medida isoladamente — a melhor avança `best`, e as piores são descartadas sem conflito de merge!).\n"
                "3. Use `idempotency_key` único (8+ caracteres) em todo `task_create`.\n"
                "4. Sempre consulte o placar RSI e `board_read` para NÃO repetir ideias já descartadas e para evoluir a partir do melhor resultado atual (`best`).\n"
                "5. Registre descobertas e hipóteses descartadas com `board_write`.\n"
                "6. Fluxo assíncrono rápido: após disparar as tarefas paralelas da onda com `task_create`, ENCERRE o turno imediatamente com um resumo curto — não fique fazendo loop de `task_wait`/`task_status`, pois o Zabot executa, verifica, mede e acorda você automaticamente quando a onda terminar.\n"
                "7. Enquanto a meta NÃO for atingida, não conclua cedo: termine cada onda com um resumo curto da lição aprendida para o Zabot iniciar a próxima onda.\n"
                "8. Nos prompts das tarefas, peça no máximo 2 execuções do comando de métrica e encerramento imediato após uma solução válida; proíba loops de microbenchmark ou micro-otimização — o Zabot mede sozinho após o turno.\n")
                .arg(m_cfg.metricCommand,
                     dirWord,
                     m_cfg.metricTarget ? QStringLiteral(" até alvo ") + QString::number(*m_cfg.metricTarget, 'g', 10) : QString(),
                     m_cfg.rsi.selectionMode,
                     m_cfg.rsi.protectedPaths.join(QStringLiteral(", ")))
                .arg(m_cfg.maxConcurrent);
        if (!m_cfg.instructionsPath.isEmpty()) {
            const QString instr = readFileText(m_cfg.instructionsPath).trimmed();
            if (!instr.isEmpty())
                s += QStringLiteral("\n## Instruções do projeto\n%1\n").arg(instr.left(12000));
        }
        return s;
    }
    QString s = QStringLiteral(
            "Você é o ORQUESTRADOR único do Zabot (modo grafo dinâmico multi-IA).\n"
            "Seu papel é decompor a meta do desenvolvedor em um DAG de subtarefas, delegar para agentes nativos\n"
            "especializados usando APENAS as ferramentas do servidor MCP `hub`, acompanhar o progresso com\n"
            "`task_wait`/`task_result`, coordenar revisões cruzadas (outro provedor), resolver conflitos e entregar\n"
            "o resultado integrado e verificado.\n\n"
            "Regras:\n"
            "- Você trabalha em modo leitura no checkout de integração; toda alteração de código vai em subtarefas (`task_create`).\n"
            "- Prefira subtarefas paralelas independentes (sem `depends_on` desnecessário) para ganhar velocidade.\n"
            "- Use `idempotency_key` descritivo e único (8+ caracteres) em todo `task_create`.\n"
            "- Use `task_wait` em vez de polling em loop com `task_status`.\n"
            "- Para revisão de código, crie uma tarefa com `role: \"review\"` e `depends_on` apontando para a tarefa de implementação (o roteador escolhe outro provedor automaticamente).\n"
            "- Ao receber `task_result`, confira `verified`, `diffstat` e possíveis conflitos de merge.\n"
            "- Quando todas as tarefas necessárias estiverem concluídas e integradas, responda com um resumo final objetivo em PT-BR.\n");
    if (!m_cfg.instructionsPath.isEmpty()) {
        const QString instr = readFileText(m_cfg.instructionsPath).trimmed();
        if (!instr.isEmpty())
            s += QStringLiteral("\n## Instruções do projeto\n%1\n").arg(instr.left(12000));
    }
    return s;
}

QString OrchestratorEngine::initialOrchestratorPrompt() const
{
    QString s = QStringLiteral("## Meta\n%1\n\n").arg(m_state.goal);
    s += QStringLiteral("## Estado inicial\n- run_id: `%1`\n- referência de integração: `%2` (`%3`)\n- integração automática: %4\n")
            .arg(m_state.runId, m_state.targetRef, m_state.targetRev.left(12),
                 m_cfg.autoIntegrate ? QStringLiteral("ligada") : QStringLiteral("desligada"));
    if (!m_cfg.verifyCommand.isEmpty())
        s += QStringLiteral("- comando de verificação: `%1`\n").arg(m_cfg.verifyCommand);
    if (!m_cfg.metricCommand.isEmpty()) {
        s += QStringLiteral("- métrica: `%1` (%2%3)\n")
                .arg(m_cfg.metricCommand,
                     m_cfg.metricDirection == goals::Direction::Minimize ? QStringLiteral("minimizar") : QStringLiteral("maximizar"),
                     m_cfg.metricTarget ? QStringLiteral(", alvo ") + QString::number(*m_cfg.metricTarget, 'g', 10) : QString());
    }
    if (m_cfg.rsi.enabled) {
        s += QStringLiteral("- onda RSI: %1%2\n")
                .arg(m_state.rsiWave + 1)
                .arg(m_cfg.rsi.maxWaves > 0 ? QStringLiteral(" / ") + QString::number(m_cfg.rsi.maxWaves) : QStringLiteral(" (ilimitadas até atingir o alvo)"));
        if (m_state.baselineMetric)
            s += QStringLiteral("- baseline: %1\n").arg(*m_state.baselineMetric, 0, 'g', 10);
        if (m_state.bestMetric)
            s += QStringLiteral("- melhor atual: %1 (`%2`)\n").arg(*m_state.bestMetric, 0, 'g', 10).arg(m_state.bestRev.left(12));
        if (!m_cfg.rsi.protectedPaths.isEmpty())
            s += QStringLiteral("- caminhos protegidos (somente leitura): %1\n").arg(m_cfg.rsi.protectedPaths.join(QStringLiteral(", ")));
    }
    s += QStringLiteral("\n## Pool de modelos disponível\n");
    for (const router::ProfileEntry &e : m_cfg.profiles) {
        s += QStringLiteral("- `%1` (%2%3%4)\n")
                .arg(e.profile.id, e.profile.agent,
                     e.profile.model.isEmpty() ? QString() : QStringLiteral(" · ") + e.profile.model,
                     e.profile.effort.isEmpty() ? QString() : QStringLiteral(" · esforço ") + e.profile.effort);
    }
    if (m_opts.resume && !m_graph.allTasks().isEmpty()) {
        s += QStringLiteral("\n## Retomada (boot_epoch %1)\nTarefas existentes:\n").arg(m_state.bootEpoch);
        for (const TaskRecord &t : m_graph.allTasks())
            s += QStringLiteral("- `%1` [%2] %3 (%4)\n").arg(t.taskId, t.status, t.title, t.role);
    }
    s += QStringLiteral("\nDecomponha e execute o plano usando as ferramentas `task_*`, `board_*`, `artifact_*`, `agents_available` e `handoff`.");
    return s;
}

QString OrchestratorEngine::wakeupOrchestratorPrompt() const
{
    if (m_cfg.rsi.enabled && !m_opts.conversation) {
        const QString dirWord = m_cfg.metricDirection == goals::Direction::Minimize
                ? QStringLiteral("minimizar") : QStringLiteral("maximizar");
        QString s = QStringLiteral("## Placar RSI — próxima onda %1%2\n")
                .arg(m_state.rsiWave + 1)
                .arg(m_cfg.rsi.maxWaves > 0 ? QStringLiteral(" / ") + QString::number(m_cfg.rsi.maxWaves) : QString());
        s += QStringLiteral("- baseline: %1 · melhor atual: %2 (`%3`) · alvo: %4 (%5)\n")
                .arg(m_state.baselineMetric ? QString::number(*m_state.baselineMetric, 'g', 10) : QStringLiteral("—"),
                     m_state.bestMetric ? QString::number(*m_state.bestMetric, 'g', 10) : QStringLiteral("—"),
                     m_state.bestRev.isEmpty() ? m_state.targetRev.left(12) : m_state.bestRev.left(12),
                     m_cfg.metricTarget ? QString::number(*m_cfg.metricTarget, 'g', 10) : QStringLiteral("—"),
                     dirWord);
        if (m_state.bestMetric && m_cfg.metricTarget) {
            const double gap = m_cfg.metricDirection == goals::Direction::Minimize
                    ? (*m_state.bestMetric - *m_cfg.metricTarget)
                    : (*m_cfg.metricTarget - *m_state.bestMetric);
            s += QStringLiteral("- distância até o alvo: %1 · aceitas: %2 · descartadas: %3 · ondas sem melhora: %4\n")
                    .arg(gap, 0, 'g', 10).arg(m_state.rsiKept).arg(m_state.rsiDiscarded).arg(m_state.wavesWithoutImprovement);
        } else {
            s += QStringLiteral("- aceitas: %1 · descartadas: %2 · ondas sem melhora: %3\n")
                    .arg(m_state.rsiKept).arg(m_state.rsiDiscarded).arg(m_state.wavesWithoutImprovement);
        }

        if (!m_state.rsiHistory.isEmpty()) {
            s += QStringLiteral("\n### Histórico recente (últimos 12 experimentos)\n");
            const int start = qMax(0, int(m_state.rsiHistory.size()) - 12);
            for (int i = start; i < m_state.rsiHistory.size(); ++i) {
                const RsiRecord &rec = m_state.rsiHistory.at(i);
                s += QStringLiteral("- onda %1 · `%2` · %3%4 · métrica %5 · %6%7\n")
                        .arg(rec.wave)
                        .arg(rec.taskId.isEmpty() ? QStringLiteral("—") : rec.taskId)
                        .arg(rec.profile.isEmpty() ? QStringLiteral("—") : rec.profile)
                        .arg(rec.effort.isEmpty() ? QString() : QLatin1Char('@') + rec.effort)
                        .arg(rec.metric ? QString::number(*rec.metric, 'g', 10) : QStringLiteral("—"))
                        .arg(rec.outcome)
                        .arg(rec.reason.isEmpty() ? QString() : QStringLiteral(" (") + rec.reason.left(80) + QLatin1Char(')'));
            }
        }

        const QList<TaskRecord> all = m_graph.allTasks();
        const int curWave = m_state.rsiWave;
        QString waveLines;
        for (const TaskRecord &t : all) {
            if (curWave > 0 && t.wave != curWave)
                continue;
            waveLines += QStringLiteral("- `%1` [%2] %3 (%4 · %5%6%7): %8\n")
                    .arg(t.taskId, t.status, t.title, t.role,
                         t.assignedProfile.isEmpty() ? QStringLiteral("—") : t.assignedProfile,
                         t.metric ? QStringLiteral(" · métrica=") + QString::number(*t.metric, 'g', 10) : QString(),
                         t.metricOutcome.isEmpty() ? QString() : QStringLiteral(" · ") + t.metricOutcome,
                         !t.error.isEmpty() ? t.error.left(200) : t.summary.left(200));
        }
        if (!waveLines.isEmpty())
            s += QStringLiteral("\n### Tarefas da última onda\n") + waveLines;
        if (!m_lastWaveNote.isEmpty())
            s += QStringLiteral("\n%1\n").arg(m_lastWaveNote.left(3000));
        if (m_state.wavesWithoutImprovement >= m_cfg.rsi.stallThreshold) {
            s += QStringLiteral("\n**Atenção (estagnação: %1 ondas sem melhora):** mude de estratégia! Evite micro-ajustes repetidos; "
                                "tente um algoritmo estruturalmente diferente, peça análise do gargalo no código e registre no quadro (`board_write`).\n")
                    .arg(m_state.wavesWithoutImprovement);
        }
        s += QStringLiteral("\nLembrete: NÃO toque em %1. Crie novas hipóteses com `task_create` (`idempotency_key` novo), aguarde com `task_wait` e avance o melhor resultado.")
                .arg(m_cfg.rsi.protectedPaths.join(QStringLiteral(", ")));
        return s;
    }
    QString s = m_opts.conversation
            ? QStringLiteral("## Atualização do grafo\nAs tarefas que você criou mudaram de estado. O resultado das concluídas já está na pasta.\n")
            : QStringLiteral("## Atualização do grafo (referência `%1` em `%2`)\n").arg(m_state.targetRef, m_state.targetRev.left(12));
    for (const TaskRecord &t : m_graph.allTasks()) {
        s += QStringLiteral("- `%1` [%2] %3 (%4%5): %6\n")
                .arg(t.taskId, t.status, t.title, t.role,
                     t.verified ? QStringLiteral(", verificado") : QString(),
                     !t.error.isEmpty() ? t.error.left(200) : t.summary.left(200));
    }
    if (!m_lastWaveNote.isEmpty())
        s += QStringLiteral("\n%1\n").arg(m_lastWaveNote.left(4000));
    if (m_state.bestMetric)
        s += QStringLiteral("\nMétrica atual da integração: %1\n").arg(*m_state.bestMetric);
    if (m_opts.conversation)
        return s + QStringLiteral("\nConfira os resultados e continue o pedido do dono. Se estiver pronto, conte o que foi feito.");
    s += QStringLiteral("\nRevise os resultados, crie novas tarefas se necessário (correção, revisão, integração) ou conclua com o resumo final em PT-BR.");
    return s;
}

void OrchestratorEngine::startOrchestratorTurn(const QString &prompt)
{
    if (m_finished || m_stopRequested || m_orchBusy)
        return;
    if (!m_opts.conversation && m_cfg.maxOrchestratorTurns > 0 && m_state.orchestratorTurns >= m_cfg.maxOrchestratorTurns) {
        finishRun(QStringLiteral("limit_reached"),
                  QStringLiteral("limite de turnos do orquestrador (%1) atingido").arg(m_cfg.maxOrchestratorTurns),
                  ExitLimit);
        return;
    }
    if (m_cfg.rsi.enabled && !m_opts.conversation && !m_waveStartedMs) {
        m_waveStartedMs = nowMs();
        if (m_cfg.waveTimeoutS > 0)
            m_waveWatchdog.start(m_cfg.waveTimeoutS * 1000);
    }
    const router::Strategy orchStrat = m_router.roleStrategy(m_cfg.orchestratorRole, router::Strategy::Failover);
    QString profileId;
    if (m_orchForceEscalate && m_cfg.autoEnabled) {
        m_orchForceEscalate = false;
        const router::RoutingDecision esc = m_router.selectEscalation(m_cfg.orchestratorRole, QString(), {}, 0, m_orchEffort);
        if (esc.found) {
            profileId = esc.selectedProfile;
            m_orchEffort = esc.selectedEffort;
            event(QStringLiteral("router.escalated"), QStringLiteral("run:%1").arg(m_state.runId), esc.toJson());
        }
    }
    if (profileId.isEmpty()) {
        if (orchStrat == router::Strategy::Auto) {
            const router::RoutingDecision dec = m_router.selectDetailed({ m_cfg.orchestratorRole, m_state.orchestratorTurns, {}, {}, {}, {}, orchStrat });
            if (dec.found) {
                profileId = dec.selectedProfile;
                m_orchEffort = dec.selectedEffort;
                event(QStringLiteral("router.decision_recorded"), QStringLiteral("run:%1").arg(m_state.runId), dec.toJson());
            }
        } else {
            m_orchEffort.clear();
            profileId = pickProfile({ m_cfg.orchestratorRole, m_state.orchestratorTurns, {}, {}, {}, {}, orchStrat });
        }
    }
    const router::ProfileEntry *entry = m_router.profile(profileId);
    if (!entry && m_opts.conversation) {
        emit turnFinished(false, QString(), QStringLiteral("Quem comanda não está disponível agora. Veja o limite da conta ou troque o modelo na Equipe."));
        emit idle();
        return;
    }
    if (!entry) {
        const qint64 availMs = m_router.earliestAvailabilityMs(m_cfg.orchestratorRole);
        if (availMs > nowMs()) {
            m_pendingOrchPrompt = prompt;
            scheduleCooldownRetry(m_cfg.orchestratorRole, availMs, QString());
            return;
        }
        finishRun(QStringLiteral("failed"),
                  QStringLiteral("Nenhum agente disponível para o papel de orquestrador (%1).").arg(m_cfg.orchestratorRole),
                  ExitSetupFailed);
        return;
    }

    ++m_state.orchestratorTurns;
    m_lastPrompt = prompt;
    m_orchBusy = true;
    m_orchDoneWave = false;
    m_needWakeup = false;
    m_lastWaveNote.clear();
    m_bus.setRecipientState(m_orchPrincipal.principalId, m_pool.isWarm(QStringLiteral("orch|%1").arg(profileId)), true);

    pool::SessionConfig sc;
    sc.key = QStringLiteral("orch|%1").arg(profileId);
    sc.profile = entry->profile;
    if (!m_orchEffort.isEmpty() && (sc.profile.effort.isEmpty() || sc.profile.effort == QLatin1String("auto")))
        sc.profile.effort = m_orchEffort;
    sc.cwd = m_integrationDir;
    sc.logPath = m_runDir + QStringLiteral("/logs/orchestrator-%1.log").arg(profileId);
    sc.systemPrompt = orchestratorSystemPrompt();
    sc.allowPermissions = m_cfg.allowPermissions;
    sc.sandbox = buildSandbox(entry->profile, m_integrationDir, false, m_opts.readOnly);
    addSessionEnvironment(sc, m_orchPrincipal);
    m_orchKey = sc.key;
    if (m_opts.conversation) {
        sc.mayWrite = [this](const QString &path, QString *reason) {
            const QString git = m_opts.folder + QStringLiteral("/.git");
            const QString clean = QDir::cleanPath(path);
            const bool inGit = clean == git || clean.startsWith(git + QLatin1Char('/'));
            *reason = m_opts.readOnly ? QStringLiteral("esta sessão é só para leitura") : QStringLiteral("o .git é só leitura");
            return !m_opts.readOnly && !inGit;
        };
        if (!m_pool.isWarm(sc.key)) {
            sc.resumeSessionId = m_agentSessions.value(profileId);
            sc.newSessionNote = m_recap ? m_recap() : QString();
        }
    }
    sc.mcpServerName = QStringLiteral("hub");
    sc.mcpTools = hub::HubServer::toolSchemasForScopes(m_orchPrincipal.scopes);
    sc.mcpInstructions = QStringLiteral("Ferramentas do hub do Zabot para coordenar o grafo de agentes.");
    sc.mcpServerFactory = [this](const QJsonObject &caps) {
        return m_hub.mcpServersForAgent(m_orchPrincipal, caps, m_opts.zabotctlPath);
    };
    sc.onToolCall = [this](const QString &name, const QJsonObject &args,
                           std::function<void(bool, const QString &, const QJsonObject &)> reply) {
        m_hub.dispatch(m_orchPrincipal, name, args, std::move(reply));
    };
    sc.onChunk = [this](const QString &t) { emit textDelta(t); };
    sc.onThought = [this](const QString &t) { emit thoughtDelta(t); };
    sc.onToolActivity = [this](const QVariantMap &tool) {
        emit toolActivity(QString(), tool.value("title").toString(), tool.value("status").toString());
        emit toolDetails(QString(), tool);
    };

    m_router.setBusyDelta(profileId, 1);
    emit turnStarted();
    say(QStringLiteral("Orquestrador (%1) — turno %2").arg(profileId).arg(m_state.orchestratorTurns));
    const int orchMaxToolCalls = (m_cfg.rsi.enabled && !m_opts.conversation)
            ? (m_cfg.maxToolCalls > 0 ? qMin(m_cfg.maxToolCalls, 15) : 15)
            : m_cfg.maxToolCalls;
    m_pool.runTurn(sc, prompt, m_cfg.turnTimeoutS * 1000, orchMaxToolCalls,
                   [this, profileId](const pool::TurnResult &r) {
        m_router.setBusyDelta(profileId, -1);
        if (const QString sid = m_pool.sessionId(m_orchKey); m_opts.conversation && !sid.isEmpty())
            m_agentSessions.insert(profileId, sid);
        if (r.ok()) {
            m_router.recordSuccess(profileId, r.firstTextMs, r.durationMs);
            m_router.scoringEngine().recordLocalEffortOutcome(profileId, m_cfg.orchestratorRole, m_orchEffort, true, false, false, 0, r.durationMs);
            if (m_outcomeSink) {
                const auto *pe = m_router.profile(profileId);
                m_outcomeSink(profileId, pe ? pe->profile.agent : QString(), r.model,
                              m_cfg.orchestratorRole, m_orchEffort, true, false, false, 0, r.durationMs);
            }
        } else if (r.kind != pool::TurnResult::Kind::Cancelled) {
            m_router.recordFailure(profileId, r.kind == pool::TurnResult::Kind::Quota, r.error);
            m_router.scoringEngine().recordLocalEffortOutcome(profileId, m_cfg.orchestratorRole, m_orchEffort, false, false, false, 0, r.durationMs);
            if (m_outcomeSink) {
                const auto *pe = m_router.profile(profileId);
                m_outcomeSink(profileId, pe ? pe->profile.agent : QString(), r.model,
                              m_cfg.orchestratorRole, m_orchEffort, false, false, false, 0, r.durationMs);
            }
        }
        if (!m_finished && m_cfg.rsi.enabled && !m_opts.conversation) {
            const auto *pe = m_router.profile(profileId);
            const auto usage = runs::turnUsage(r.usage, pe ? pe->profile.agent : QString(), r.model,
                                               r.durationMs, m_retryingOrch);
            runs::accumulate(m_waveUsage, usage);
            runs::accumulate(m_state.usage, usage);
            event("orchestration.rsi_turn_measured", "run:" + m_state.runId,
                  {{"profile", profileId}, {"wave", m_state.rsiWave + 1}, {"usage", usage}});
            persist();
        }
        m_retryingOrch = !r.ok();
        onOrchestratorTurn(r);
    });
}

void OrchestratorEngine::onOrchestratorTurn(const pool::TurnResult &r)
{
    m_orchBusy = false;
    m_bus.setRecipientState(m_orchPrincipal.principalId, true, false);
    if (m_finished)
        return;
    if (m_opts.conversation && !m_stopRequested) {
        const bool interrupted = m_interrupted || r.kind == pool::TurnResult::Kind::Cancelled;
        if (r.kind == pool::TurnResult::Kind::Quota && !interrupted && !m_opts.firstChoiceOnly.contains(m_cfg.orchestratorRole)) {
            const QString next = pickProfile({ m_cfg.orchestratorRole, 0, {}, {}, {}, {}, router::Strategy::Failover });
            if (!next.isEmpty()) {
                say(QStringLiteral("Limite atingido; continuando com %1.").arg(next));
                startOrchestratorTurn(m_lastPrompt);
                return;
            }
        }
        m_lastOrchText = r.text;
        m_state.finalSummary = r.text;
        persist();
        emit turnFinished(r.ok(), r.text, r.ok() ? QString() : interrupted ? QStringLiteral("Interrompido.") : r.error);
        settleConversation();
        return;
    }
    if (m_stopRequested || r.kind == pool::TurnResult::Kind::Cancelled) {
        finishRun(m_stopStatus.isEmpty() ? QStringLiteral("stopped") : m_stopStatus,
                  m_stopReason.isEmpty() ? QStringLiteral("parado") : m_stopReason,
                  m_stopStatus == QLatin1String("limit_reached") ? ExitLimit : ExitStopped);
        return;
    }
    if (!r.ok()) {
        if (m_cfg.rsi.enabled && r.kind == pool::TurnResult::Kind::Timeout
            && (m_graph.activeCount() > 0 || m_graph.queuedCount() > 0 || m_rsiProposalBusy || !m_rsiProposalQueue.isEmpty())) {
            say(QStringLiteral("Orquestrador atingiu tempo limite aguardando tarefas ativas (%1 em execução, %2 na fila); retomará automaticamente ao fim da onda.")
                        .arg(m_graph.activeCount()).arg(m_graph.queuedCount()));
            if (!m_orchKey.isEmpty())
                m_pool.evict(m_orchKey);
            scheduleReadyTasks();
            return;
        }
        say(QStringLiteral("Turno do orquestrador falhou (%1): %2").arg(QLatin1String(pool::TurnResult::kindName(r.kind)), r.error));
        // Failover if another orchestrator profile is available.
        const QString alt = m_router.select({ m_cfg.orchestratorRole, m_state.orchestratorTurns, {}, {}, {}, {},
                                              router::Strategy::Failover });
        if (!alt.isEmpty() && (m_cfg.maxOrchestratorTurns == 0 || m_state.orchestratorTurns < m_cfg.maxOrchestratorTurns)) {
            startOrchestratorTurn(m_lastPrompt);
            return;
        }
        const qint64 availMs = m_router.earliestAvailabilityMs(m_cfg.orchestratorRole);
        if (m_cfg.rsi.enabled && availMs > nowMs()) {
            m_pendingOrchPrompt = m_lastPrompt;
            scheduleCooldownRetry(m_cfg.orchestratorRole, availMs, QString());
            return;
        }
        finishRun(QStringLiteral("failed"), r.error, ExitFailed);
        return;
    }

    m_lastOrchText = r.text;
    m_state.finalSummary = r.text;
    persist();

    if (m_graph.activeCount() > 0 || m_graph.queuedCount() > 0 || m_rsiProposalBusy || !m_rsiProposalQueue.isEmpty()) {
        say(QStringLiteral("Orquestrador aguardando tarefas ativas (%1 em execução, %2 na fila).")
                    .arg(m_graph.activeCount()).arg(m_graph.queuedCount()));
        scheduleReadyTasks();
        return;
    }
    if (m_cfg.rsi.enabled) {
        if (m_cfg.rsi.selectionMode == QLatin1String("wave_integrate") && !m_cfg.metricCommand.isEmpty() && !m_metricRunning) {
            m_metricRunning = true;
            runMetricSamples(m_integrationDir, m_cfg.rsi.samples,
                             QStringLiteral("wave-%1").arg(m_state.rsiWave + 1),
                             [this](bool ok, std::optional<double> val, const QList<double> &, const QString &err) {
                m_metricRunning = false;
                if (m_finished || m_stopRequested)
                    return;
                auto afterCheck = [this]() { finishRsiWaveAndContinue(); };
                if (ok && val && isBetterMetric(*val, m_state.bestMetric)) {
                    auto commitWave = [this, afterCheck](double finalVal) {
                        m_state.bestMetric = finalVal;
                        m_state.bestRev = m_state.targetRev;
                        ++m_state.rsiKept;
                        m_waveImproved = true;
                        RsiRecord rec;
                        rec.wave = m_state.rsiWave + 1;
                        rec.rev = m_state.bestRev;
                        rec.metric = finalVal;
                        rec.bestAfter = finalVal;
                        rec.outcome = QStringLiteral("kept");
                        rec.via = QStringLiteral("wave");
                        rec.timestampMs = nowMs();
                        recordRsiEvent(rec);
                        event(QStringLiteral("orchestration.rsi_candidate_evaluated"),
                              QStringLiteral("run:%1").arg(m_state.runId),
                              QJsonObject{ { "wave", rec.wave }, { "outcome", "kept" }, { "via", "wave" },
                                           { "metric", finalVal }, { "commit", m_state.bestRev } });
                        say(QStringLiteral("  ★ onda %1 aceita: métrica %2").arg(rec.wave).arg(finalVal, 0, 'g', 10));
                        persist();
                        if (m_cfg.rsi.stopOnGoal && hitsMetricTarget(finalVal)) {
                            m_state.rsiWave = qMax(m_state.rsiWave, rec.wave);
                            event(QStringLiteral("orchestration.rsi_goal_met"),
                                  QStringLiteral("run:%1").arg(m_state.runId),
                                  QJsonObject{ { "wave", m_state.rsiWave }, { "commit", m_state.bestRev }, { "metric", finalVal } });
                            finishRun(QStringLiteral("goal_met"),
                                      QStringLiteral("Meta atingida (%1 vs alvo %2).").arg(finalVal, 0, 'g', 10).arg(*m_cfg.metricTarget, 0, 'g', 10),
                                      ExitCompleted);
                            return;
                        }
                        afterCheck();
                    };
                    if (m_cfg.rsi.confirmSamples > 0 && hitsMetricTarget(*val)) {
                        runMetricSamples(m_integrationDir, m_cfg.rsi.confirmSamples,
                                         QStringLiteral("confirm-wave-%1").arg(m_state.rsiWave + 1),
                                         [this, firstVal = *val, commitWave, afterCheck](bool cok, std::optional<double> cval, const QList<double> &, const QString &cerr) {
                            if (m_finished || m_stopRequested)
                                return;
                            const bool confirmed = cok && cval && isBetterMetric(*cval, m_state.bestMetric) && hitsMetricTarget(*cval);
                            event(QStringLiteral("orchestration.rsi_goal_confirmation"),
                                  QStringLiteral("run:%1").arg(m_state.runId),
                                  QJsonObject{ { "wave", m_state.rsiWave + 1 }, { "metric", firstVal },
                                               { "confirm_metric", cval ? QJsonValue(*cval) : QJsonValue() },
                                               { "confirmed", confirmed } });
                            if (!confirmed) {
                                ++m_state.rsiDiscarded;
                                RsiRecord rec;
                                rec.wave = m_state.rsiWave + 1;
                                rec.rev = m_state.targetRev;
                                rec.metric = cval ? cval : std::optional<double>(firstVal);
                                rec.bestAfter = m_state.bestMetric;
                                rec.outcome = QStringLiteral("unconfirmed");
                                rec.via = QStringLiteral("wave");
                                rec.reason = cerr.isEmpty() ? QStringLiteral("não confirmou o alvo") : cerr;
                                rec.timestampMs = nowMs();
                                recordRsiEvent(rec);
                                const QString rollback = m_state.bestRev;
                                revertWave(rollback, afterCheck);
                                return;
                            }
                            commitWave(*cval);
                        });
                        return;
                    }
                    commitWave(*val);
                    return;
                }
                // Rollback regressed or failed wave back to bestRev!
                ++m_state.rsiDiscarded;
                RsiRecord rec;
                rec.wave = m_state.rsiWave + 1;
                rec.rev = m_state.targetRev;
                rec.metric = val;
                rec.bestAfter = m_state.bestMetric;
                rec.outcome = (ok && val) ? QStringLiteral("discarded") : QStringLiteral("metric_failed");
                rec.via = QStringLiteral("wave");
                rec.reason = (ok && val) ? QStringLiteral("não melhorou o melhor atual") : err;
                rec.timestampMs = nowMs();
                recordRsiEvent(rec);
                const QString rollback = m_state.bestRev;
                if (!rollback.isEmpty() && rollback != m_state.targetRev) {
                    event(QStringLiteral("orchestration.rsi_wave_reverted"),
                          QStringLiteral("run:%1").arg(m_state.runId),
                          QJsonObject{ { "wave", rec.wave }, { "reverted_from", m_state.targetRev }, { "to_rev", rollback },
                                       { "reason", rec.reason } });
                    say(QStringLiteral("  ↩ onda %1 revertida para %2 (%3)").arg(rec.wave).arg(rollback.left(12), rec.reason));
                    revertWave(rollback, afterCheck);
                    return;
                }
                afterCheck();
            });
            return;
        }
        finishRsiWaveAndContinue();
        return;
    }
    if (m_needWakeup) {
        startOrchestratorTurn(wakeupOrchestratorPrompt());
        return;
    }
    if (!m_cfg.metricCommand.isEmpty() && !m_metricRunning) {
        m_metricRunning = true;
        runMetricCheck([this](bool ok, std::optional<double> val, const QString &err) {
            m_metricRunning = false;
            if (m_finished || m_stopRequested)
                return;
            if (ok && val) {
                if (isBetterMetric(*val, m_state.bestMetric)) {
                    m_state.bestMetric = *val;
                    m_state.bestRev = m_state.targetRev;
                }
                persist();
                say(QStringLiteral("Métrica na integração: %1").arg(*val));
                if (m_cfg.metricTarget && hitsMetricTarget(*val)) {
                    finishRun(QStringLiteral("goal_met"),
                              QStringLiteral("Meta atingida (%1 vs alvo %2).").arg(*val).arg(*m_cfg.metricTarget),
                              ExitCompleted);
                    return;
                }
                if (m_cfg.maxOrchestratorTurns == 0 || m_state.orchestratorTurns < m_cfg.maxOrchestratorTurns) {
                    m_lastWaveNote = QStringLiteral("Métrica medida em `%1`: %2 (ainda não atingiu o alvo %3).")
                            .arg(m_state.targetRef.left(40)).arg(*val)
                            .arg(m_cfg.metricTarget ? QString::number(*m_cfg.metricTarget) : QStringLiteral("—"));
                    startOrchestratorTurn(wakeupOrchestratorPrompt());
                    return;
                }
                finishRun(QStringLiteral("limit_reached"),
                          QStringLiteral("Limite de turnos atingido sem bater o alvo (%1 vs %2).")
                                  .arg(*val).arg(m_cfg.metricTarget ? QString::number(*m_cfg.metricTarget) : QStringLiteral("—")),
                          ExitLimit);
                return;
            }
            say(QStringLiteral("Falha ao medir métrica: %1").arg(err));
            finishRun(QStringLiteral("failed"), QStringLiteral("Falha ao medir métrica: %1").arg(err), ExitFailed);
        });
        return;
    }
    finishRun(QStringLiteral("completed"), QStringLiteral("Todas as tarefas concluídas."), ExitCompleted);
}

void OrchestratorEngine::settleConversation()
{
    if (m_finished || m_stopRequested || m_orchBusy || !m_ready)
        return;
    if (!m_userPrompts.isEmpty()) {
        const QString prompt = m_userPrompts.join(QStringLiteral("\n\n"));
        m_userPrompts.clear();
        m_interrupted = false;
        m_wakeups = 0;
        startOrchestratorTurn(prompt);
        return;
    }
    if (!m_interrupted && (m_graph.activeCount() > 0 || m_graph.queuedCount() > 0)) {
        scheduleReadyTasks();
        return;
    }
    if (m_needWakeup && !m_interrupted) {
        m_needWakeup = false;
        maybeWakeOrchestrator();
        return;
    }
    emit idle();
}

bool OrchestratorEngine::isWorking() const
{
    return m_orchBusy || m_graph.activeCount() > 0 || !m_userPrompts.isEmpty();
}

void OrchestratorEngine::interrupt()
{
    if (m_finished)
        return;
    m_interrupted = true;
    m_userPrompts.clear();
    m_needWakeup = false;
    for (const TaskRecord &t : m_graph.allTasks()) {
        if (!t.isTerminal())
            toolTaskCancel({ { "task_id", t.taskId }, { "reason", "Interrompido pelo dono." } }, [](bool, const QString &, const QJsonObject &) {});
    }
    if (m_orchBusy)
        m_pool.cancelTurn(m_orchKey);
    else
        emit idle();
}

void OrchestratorEngine::runRoleTurn(const QString &role, const QString &prompt, std::function<void(bool, const QString &)> done)
{
    const router::ProfileEntry *entry = m_router.profile(m_cfg.roleOrder.value(role).value(0));
    if (!entry || m_finished) {
        done(false, QStringLiteral("nenhum agente no papel %1").arg(role));
        return;
    }
    pool::SessionConfig sc;
    sc.key = QStringLiteral("role|%1|%2").arg(role).arg(nowMs());
    sc.profile = entry->profile;
    sc.cwd = m_integrationDir;
    sc.logPath = m_runDir + QStringLiteral("/logs/role-%1.log").arg(role);
    sc.allowPermissions = false;
    sc.sandbox = buildSandbox(entry->profile, sc.cwd, false, true);
    sc.mayWrite = [](const QString &, QString *reason) {
        *reason = QStringLiteral("este papel só lê");
        return false;
    };
    m_pool.runTurn(sc, prompt, qMin(m_cfg.turnTimeoutS, 600) * 1000, 0, [this, key = sc.key, done](const pool::TurnResult &r) {
        QTimer::singleShot(0, this, [this, key]() { m_pool.evict(key); });
        done(r.ok(), r.ok() ? r.text : r.error);
    });
}

void OrchestratorEngine::maybeWakeOrchestrator()
{
    if (m_finished || m_stopRequested || m_orchBusy || m_metricRunning || m_metricJobActive || !m_metricQueue.isEmpty()
        || m_rsiBaselineRunning || m_rsiProposalBusy || !m_rsiProposalQueue.isEmpty())
        return;
    if (m_opts.conversation) {
        if (m_interrupted || m_graph.activeCount() > 0 || m_graph.queuedCount() > 0)
            return;
        if (++m_wakeups > m_cfg.maxOrchestratorTurns) {
            emit turnFinished(false, QString(), QStringLiteral("A sessão parou depois de %1 rodadas sem um pedido seu.").arg(m_cfg.maxOrchestratorTurns));
            emit idle();
            return;
        }
    }
    if (m_graph.activeCount() == 0 && m_graph.queuedCount() == 0) {
        if (m_cfg.rsi.enabled && !m_opts.conversation) {
            finishRsiWaveAndContinue();
            return;
        }
        startOrchestratorTurn(wakeupOrchestratorPrompt());
    }
}

void OrchestratorEngine::revertWave(const QString &rollback, std::function<void()> done)
{
    m_state.pendingRef = {{"rollback", true}, {"commit", rollback}};
    persist();
    if (m_storageFailed)
        return;
    goals::git::run(this, m_state.repoRoot, {"update-ref", m_state.targetRef, rollback, m_state.targetRev},
                    [this, rollback, done](const goals::ProcessResult &result) {
        if (!result.ok()) {
            finishRun("failed", QStringLiteral("Conflito ao reverter a onda RSI."), ExitFailed);
            return;
        }
        m_state.targetRev = rollback;
        m_state.pendingRef = {};
        persist();
        updateIntegrationCheckout(rollback, [this, done](bool ok, const QString &error) {
            if (ok)
                done();
            else
                finishRun("failed", error, ExitFailed);
        });
    });
}

void OrchestratorEngine::finishRsiWaveAndContinue()
{
    if (m_finished || m_stopRequested || m_orchBusy || m_metricRunning || m_metricJobActive || !m_metricQueue.isEmpty()
        || m_rsiBaselineRunning || m_rsiProposalBusy || !m_rsiProposalQueue.isEmpty()
        || m_graph.activeCount() > 0 || m_graph.queuedCount() > 0) {
        return;
    }
    if (m_state.bestMetric && m_cfg.rsi.stopOnGoal && hitsMetricTarget(*m_state.bestMetric)) {
        event(QStringLiteral("orchestration.rsi_goal_met"),
              QStringLiteral("run:%1").arg(m_state.runId),
              QJsonObject{ { "wave", m_state.rsiWave }, { "commit", m_state.bestRev }, { "metric", *m_state.bestMetric } });
        finishRun(QStringLiteral("goal_met"),
                  QStringLiteral("Meta atingida (%1 vs alvo %2).")
                          .arg(*m_state.bestMetric, 0, 'g', 10).arg(*m_cfg.metricTarget, 0, 'g', 10),
                  ExitCompleted);
        return;
    }
    ++m_state.rsiWave;
    if (m_waveImproved)
        m_state.wavesWithoutImprovement = 0;
    else
        ++m_state.wavesWithoutImprovement;
    const bool improved = m_waveImproved;
    const int waveTasks = m_waveTaskCount;
    m_waveImproved = false;
    m_waveTaskCount = 0;

    event(QStringLiteral("orchestration.rsi_wave_finished"),
          QStringLiteral("run:%1").arg(m_state.runId),
          QJsonObject{ { "wave", m_state.rsiWave },
                       { "improved", improved },
                       { "best_metric", m_state.bestMetric ? QJsonValue(*m_state.bestMetric) : QJsonValue() },
                       { "best_rev", m_state.bestRev },
                       { "waves_without_improvement", m_state.wavesWithoutImprovement },
                       { "kept", m_state.rsiKept },
                       { "discarded", m_state.rsiDiscarded },
                       { "wall_ms", nowMs() - m_waveStartedMs }, { "usage", m_waveUsage },
                       { "tasks_in_wave", waveTasks } });
    m_waveWatchdog.stop();
    m_waveStartedMs = 0;
    m_waveUsage = {};
    persist();
    say(QStringLiteral("Onda RSI %1 concluída (melhor=%2, sem_melhora=%3, aceitas=%4, descartadas=%5).")
                .arg(m_state.rsiWave)
                .arg(m_state.bestMetric ? QString::number(*m_state.bestMetric, 'g', 10) : QStringLiteral("—"))
                .arg(m_state.wavesWithoutImprovement)
                .arg(m_state.rsiKept)
                .arg(m_state.rsiDiscarded));

    if (m_cfg.rsi.maxWaves > 0 && m_state.rsiWave >= m_cfg.rsi.maxWaves) {
        finishRun(QStringLiteral("limit_reached"),
                  QStringLiteral("Limite de ondas RSI (%1) atingido sem bater o alvo.").arg(m_cfg.rsi.maxWaves),
                  ExitLimit);
        return;
    }
    if (m_cfg.maxOrchestratorTurns > 0 && m_state.orchestratorTurns >= m_cfg.maxOrchestratorTurns) {
        finishRun(QStringLiteral("limit_reached"),
                  QStringLiteral("Limite de turnos do orquestrador (%1) atingido sem bater o alvo.").arg(m_cfg.maxOrchestratorTurns),
                  ExitLimit);
        return;
    }

    // Emit stall signal and pivot at stallThreshold * 2^k (e.g. 3, 6, 12, 24...).
    if (m_state.wavesWithoutImprovement >= m_cfg.rsi.stallThreshold
        && (m_state.wavesWithoutImprovement % m_cfg.rsi.stallThreshold == 0)) {
        const int ratio = m_state.wavesWithoutImprovement / m_cfg.rsi.stallThreshold;
        if ((ratio & (ratio - 1)) == 0) {
            event(QStringLiteral("orchestration.rsi_stalled"),
                  QStringLiteral("run:%1").arg(m_state.runId),
                  QJsonObject{ { "wave", m_state.rsiWave },
                               { "waves_without_improvement", m_state.wavesWithoutImprovement },
                               { "best_metric", m_state.bestMetric ? QJsonValue(*m_state.bestMetric) : QJsonValue() },
                               { "best_rev", m_state.bestRev } });
            say(QStringLiteral("Aviso RSI: %1 ondas sem melhora; renovando sessão e escalando estratégia.").arg(m_state.wavesWithoutImprovement));
            if (!m_orchKey.isEmpty())
                m_pool.evict(m_orchKey);
            m_orchForceEscalate = true;
            m_lastWaveNote += QStringLiteral("\n[Pivô RSI]: %1 ondas seguidas sem melhora. Mude de abordagem algorítmica.\n")
                    .arg(m_state.wavesWithoutImprovement);
        }
    }
    if (m_cfg.rsi.sessionMaxTurns > 0 && (m_state.rsiWave % m_cfg.rsi.sessionMaxTurns == 0) && !m_orchKey.isEmpty()) {
        m_pool.evict(m_orchKey);
    }

    if (m_cfg.rsi.pauseS > 0) {
        m_wavePauseTimer.start(m_cfg.rsi.pauseS * 1000);
        return;
    }
    startOrchestratorTurn(wakeupOrchestratorPrompt());
}

void OrchestratorEngine::scheduleCooldownRetry(const QString &role, qint64 untilMs, const QString &taskId)
{
    const qint64 delayMs = qBound<qint64>(250LL, untilMs - nowMs() + 250LL, 300000LL);
    event(QStringLiteral("orchestration.wait_scheduled"),
          taskId.isEmpty() ? QStringLiteral("run:%1").arg(m_state.runId) : QStringLiteral("task:%1").arg(taskId),
          QJsonObject{ { "role", role }, { "until_ms", double(untilMs) }, { "task_id", taskId } });
    say(QStringLiteral("Aguardando liberação de cota/cooldown para papel \"%1\" (%2s)...")
                .arg(role).arg(qMax<qint64>(1, delayMs / 1000)));
    if (!m_cooldownTimer.isActive() || delayMs < m_cooldownTimer.remainingTime())
        m_cooldownTimer.start(int(delayMs));
}

void OrchestratorEngine::sendUserPrompt(const QString &prompt)
{
    if (m_finished || m_stopRequested)
        return;
    if (m_opts.conversation) {
        m_userPrompts << prompt;
        settleConversation();
        return;
    }
    if (m_orchBusy) {
        m_lastWaveNote += QStringLiteral("\n[Novo pedido do dono]: %1\n").arg(prompt);
        m_needWakeup = true;
        return;
    }
    m_state.goal = prompt;
    startOrchestratorTurn(QStringLiteral("## Novo pedido do dono\n%1\n").arg(prompt));
}

void OrchestratorEngine::scheduleReadyTasks()
{
    if (m_finished || m_stopRequested)
        return;

    // Cascade fail queued tasks whose dependencies failed or were cancelled.
    bool changed = false;
    for (const TaskRecord &t : m_graph.allTasks()) {
        if (t.status != QLatin1String("queued"))
            continue;
        QString badDep;
        if (m_graph.hasFailedDependency(t.taskId, &badDep)) {
            failTask(t.taskId, QStringLiteral("Dependência %1 falhou ou foi cancelada.").arg(badDep));
            changed = true;
        }
    }

    int running = m_graph.activeCount();
    if (running < m_cfg.maxConcurrent) {
        const QList<TaskRecord> ready = m_graph.readyTasks();
        for (const TaskRecord &t : ready) {
            if (running >= m_cfg.maxConcurrent)
                break;
            startTask(t.taskId);
            if (const TaskRecord *after = m_graph.find(t.taskId); after && after->status == QLatin1String("working")) {
                ++running;
                changed = true;
            }
        }
    }
    if (changed) {
        emitPlan();
        persist();
    }
    maybeWakeOrchestrator();
}

void OrchestratorEngine::startTask(const QString &taskId)
{
    TaskRecord *t = m_graph.find(taskId);
    if (!t || t->status != QLatin1String("queued"))
        return;

    QSet<QString> excludeProviders;
    if (m_cfg.diversityForReview && t->role == QLatin1String("review"))
        excludeProviders = m_graph.dependencyProviders(taskId);

    router::SelectionRequest req;
    req.role = t->role;
    req.slotIndex = int(t->seq);
    req.preferredProfile = t->requestedAgent;
    req.excludeProviders = excludeProviders;
    req.strategy = m_router.roleStrategy(t->role, router::Strategy::Rotate);
    QString profileId;
    if (req.strategy == router::Strategy::Auto) {
        router::RoutingDecision dec = m_router.selectDetailed(req);
        if (!dec.found && !excludeProviders.isEmpty()) {
            req.excludeProviders.clear();
            dec = m_router.selectDetailed(req);
        }
        if (dec.found) {
            profileId = dec.selectedProfile;
            m_taskEfforts.insert(taskId, dec.selectedEffort);
            event(QStringLiteral("router.decision_recorded"), QStringLiteral("task:%1").arg(taskId), dec.toJson());
        }
    } else {
        profileId = pickProfile(req);
        if (profileId.isEmpty() && !excludeProviders.isEmpty()) {
            // Relax diversity if no second provider is available.
            req.excludeProviders.clear();
            profileId = pickProfile(req);
        }
    }
    if (profileId.isEmpty()) {
        if (m_router.hasBusyEnabledProfile(t->role, excludeProviders)) {
            t->substatus = QStringLiteral("waiting_agent");
            return;
        }
        const qint64 availMs = m_router.earliestAvailabilityMs(t->role);
        if (availMs > nowMs()) {
            t->substatus = QStringLiteral("waiting_cooldown");
            scheduleCooldownRetry(t->role, availMs, taskId);
            return;
        }
        failTask(taskId, QStringLiteral("Nenhum agente disponível para o papel \"%1\".").arg(t->role));
        return;
    }

    const router::ProfileEntry *entry = m_router.profile(profileId);
    t->status = QStringLiteral("working");
    t->substatus = QStringLiteral("running");
    t->assignedProfile = profileId;
    t->assignedAgent = entry->profile.agent;
    t->assignedAccount = entry->account;
    reserveTaskProfile(taskId, profileId);
    t->bootEpoch = m_state.bootEpoch;
    t->baseRev = m_state.targetRev;
    t->updatedAtMs = nowMs();
    ++t->attempts;

    const hub::Principal p = m_hub.createPrincipal(QStringLiteral("principal:%1").arg(taskId), taskId,
                                                   t->role, t->depth, scopesFor(t->role));
    t->principalId = p.principalId;
    m_taskPrincipals.insert(taskId, p);
    m_bus.registerRecipient(p.principalId, m_pool.isWarm(QStringLiteral("%1|%2").arg(taskId, profileId)),
                            [this, taskId](const bus::Envelope &env, bool) {
        if (m_finished || m_stopRequested)
            return;
        TaskRecord *rec = m_graph.find(taskId);
        if (!rec || rec->isTerminal())
            return;
        m_lastWaveNote += QStringLiteral("\n[Mensagem entregue para %1]: %2\n").arg(taskId, env.body.left(400));
        // If the task session is already idle, trigger a compact follow-up turn.
        const QString pKey = QStringLiteral("%1|%2").arg(taskId, rec->assignedProfile);
        if (!m_pool.isBusy(pKey) && rec->status == QLatin1String("working"))
            runTaskAgent(taskId, env.body);
    });

    event(QStringLiteral("orchestration.task_admitted"), QStringLiteral("task:%1").arg(taskId),
          QJsonObject{ { "task_id", taskId }, { "agent_id", entry->profile.agent },
                       { "account_id", entry->account }, { "warm", m_pool.isWarm(QStringLiteral("%1|%2").arg(taskId, profileId)) } });
    event(QStringLiteral("identity.principal_created"), QStringLiteral("principal:%1").arg(p.principalId),
          QJsonObject{ { "principal_id", p.principalId }, { "task_id", taskId }, { "agent_id", entry->profile.agent },
                       { "depth", t->depth }, { "scopes", QJsonArray::fromStringList(p.scopes) } });
    say(QStringLiteral("  tarefa %1 (%2 · %3) → %4").arg(taskId, t->title, t->role, profileId));

    if (m_opts.readOnly)
        t->workspaceMode = QStringLiteral("readonly");
    const bool needsWorktree = (t->workspaceMode == QLatin1String("new")) && (t->role != QLatin1String("review"));
    if (!needsWorktree) {
        t->worktreePath = m_integrationDir;
        notifyWaiters(taskId);
        runTaskAgent(taskId, taskUserPrompt(*t));
        return;
    }

    prepareTaskFolder(taskId);
}

void OrchestratorEngine::afterFolderWork(std::function<void(std::function<void()>)> work)
{
    m_folderWork.append(std::move(work));
    if (!m_folderBusy)
        nextFolderWork();
}

void OrchestratorEngine::nextFolderWork()
{
    m_folderBusy = !m_folderWork.isEmpty();
    if (m_folderBusy)
        m_folderWork.takeFirst()([this]() { nextFolderWork(); });
}

// Chooses the commit from which the task starts: the integration, or what the session's folder has right now.
void OrchestratorEngine::prepareTaskFolder(const QString &taskId)
{
    if (!m_opts.conversation) {
        takeTaskSlot(taskId);
        return;
    }
    afterFolderWork([this, taskId](std::function<void()> next) {
        util::runInWorker(this, [folder = m_opts.folder, ref = m_opts.refPrefix + QStringLiteral("/%1-base").arg(taskId)]() {
            return workspace::snapshotFolder(folder, ref, QStringLiteral("zabot: base"));
        }, [this, taskId, next](const workspace::Snapshot &s) {
            next();
            TaskRecord *t = m_graph.find(taskId);
            if (m_finished || !t || t->isTerminal())
                return;
            if (!s.ok) {
                failTask(taskId, s.error);
                return;
            }
            t->baseRev = s.commit;
            takeTaskSlot(taskId);
        });
    });
}

void OrchestratorEngine::takeTaskSlot(const QString &taskId)
{
    const TaskRecord *t = m_graph.find(taskId);
    if (!t || t->isTerminal() || m_finished)
        return;
    // One request at a time per task: two answers would start the task twice. What changes meanwhile is asked again after.
    if (m_slotAsking.contains(taskId)) {
        m_slotAsking.insert(taskId, true);
        return;
    }
    // Reuse a held warm slot (locked by us with a live ACP process) before calling workspace::takeSlot().
    // Key by (slot, profile) only: AcpClient::startFreshSession() sets effort natively on each session/new.
    if (m_cfg.rsi.enabled && m_cfg.rsi.warmSlots && !m_opts.conversation
        && m_opts.toolsFolder.isEmpty() && !m_idleWarmSlots.isEmpty()) {
        int chosenNum = -1;
        for (auto it = m_idleWarmSlots.cbegin(); it != m_idleWarmSlots.cend(); ++it) {
            const QString candKey = QStringLiteral("slot-%1|%2").arg(it.key()).arg(t->assignedProfile);
            if (m_pool.isWarm(candKey) && !m_pool.isBusy(candKey)) {
                chosenNum = it.key();
                break;
            }
        }
        if (chosenNum < 0)
            chosenNum = m_idleWarmSlots.cbegin().key();
        workspace::Slot warmSlot = m_idleWarmSlots.take(chosenNum);
        const QString wantKey = QStringLiteral("slot-%1|%2").arg(chosenNum).arg(t->assignedProfile);
        const QString slotPrefix = QStringLiteral("slot-%1|").arg(chosenNum);
        for (const QString &k : m_pool.keys()) {
            if (k.startsWith(slotPrefix) && k != wantKey && !m_pool.isBusy(k))
                m_pool.evict(k);
        }
        const QString baseRev = t->baseRev;
        m_slotAsking.insert(taskId, false);
        util::runInWorker(this, [wt = warmSlot.path, baseRev]() {
            const util::CommandResult r1 = util::git(wt, { QStringLiteral("reset"), QStringLiteral("--hard"), baseRev });
            if (!r1.ok())
                return r1.failure();
            const util::CommandResult r2 = util::git(wt, { QStringLiteral("clean"), QStringLiteral("-fd") });
            return r2.ok() ? QString() : r2.failure();
        }, [this, taskId, warmSlot](const QString &err) {
            m_slotAsking.take(taskId);
            TaskRecord *rec = m_graph.find(taskId);
            if (m_finished || m_stopRequested || !rec || rec->isTerminal()) {
                m_idleWarmSlots.insert(warmSlot.number, warmSlot);
                return;
            }
            if (!err.isEmpty()) {
                util::runInWorker(this, [warmSlot]() {
                    workspace::releaseSlot(warmSlot, QString());
                    return 0;
                }, [this, taskId](int) { takeTaskSlot(taskId); });
                return;
            }
            m_slotWaiters.remove(taskId);
            m_taskSlots.insert(taskId, warmSlot);
            rec->worktreePath = warmSlot.path;
            rec->substatus = QStringLiteral("running");
            rec->branchRef = m_opts.refPrefix + QLatin1Char('/') + taskId;
            event(QStringLiteral("workspaces.workspace_ready"), QStringLiteral("task:%1").arg(taskId),
                  QJsonObject{ { "workspace_id", taskId }, { "root_path", rec->worktreePath },
                               { "base_ref", rec->baseRev }, { "branch_name", rec->branchRef },
                               { "warm_slot", true } });
            notifyWaiters(taskId);
            persist();
            runTaskAgent(taskId, taskUserPrompt(*rec));
        });
        return;
    }
    m_slotAsking.insert(taskId, false);
    const workspace::SlotRequest rq{ m_opts.slotsFolder, m_state.repoRoot, t->baseRev, m_state.runId + QLatin1Char('/') + taskId,
                                     m_opts.maxSlots, m_opts.minFreeBytes };
    struct Answer {
        workspace::SlotAnswer slot;
        QString folder;
    };
    util::runInWorker(this, [rq]() { return Answer{ workspace::takeSlot(rq), workspace::slotFolder(rq.root, rq.repoRoot) }; },
                      [this, taskId, rq](const Answer &a) {
        const bool askAgain = m_slotAsking.take(taskId);
        TaskRecord *rec = m_graph.find(taskId);
        if (m_finished || m_stopRequested || !rec || rec->isTerminal())
            return; // the last copy of the slot goes away here, and with it the lock
        if (a.slot.busy) {
            const qint64 since = m_slotWaiters.value(taskId, nowMs());
            if (m_opts.conversation && m_taskSlots.isEmpty() && nowMs() - since > 120000) {
                m_slotWaiters.remove(taskId);
                failTask(taskId, QStringLiteral("As pastas temporárias deste projeto estão ocupadas por outras sessões. Faça esta parte na própria pasta."));
                return;
            }
            m_slotWaiters.insert(taskId, since);
            rec->substatus = QStringLiteral("waiting_folder");
            m_watcher.addPath(a.folder);
            m_slotTimer.start(30000);
            if (askAgain)
                takeTaskSlot(taskId);
            return;
        }
        m_slotWaiters.remove(taskId);
        if (!a.slot.rescuedRef.isEmpty())
            say(QStringLiteral("  trabalho não salvo de outra tarefa foi guardado em %1").arg(a.slot.rescuedRef));
        if (!a.slot.slot.valid()) {
            failTask(taskId, a.slot.error);
            return;
        }
        m_taskSlots.insert(taskId, a.slot.slot);
        rec->worktreePath = a.slot.slot.path;
        rec->substatus = QStringLiteral("running");
        rec->branchRef = m_opts.refPrefix + QLatin1Char('/') + taskId;
        event(QStringLiteral("workspaces.workspace_ready"), QStringLiteral("task:%1").arg(taskId),
              QJsonObject{ { "workspace_id", taskId }, { "root_path", rec->worktreePath },
                           { "base_ref", rec->baseRev }, { "branch_name", rec->branchRef } });
        notifyWaiters(taskId);
        persist();
        runTaskAgent(taskId, taskUserPrompt(*rec));
    });
}

void OrchestratorEngine::retrySlotWaiters()
{
    for (const QString &taskId : m_slotWaiters.keys())
        takeTaskSlot(taskId);
}

// Ends the agent of a finished task and gives its folder to the next one. Called later, because the agent's own
// callback may be what finished the task.
void OrchestratorEngine::reserveTaskProfile(const QString &taskId, const QString &profileId)
{
    const QString prev = m_reservedProfiles.value(taskId);
    if (prev == profileId)
        return;
    if (!prev.isEmpty())
        m_router.setBusyDelta(prev, -1);
    if (profileId.isEmpty()) {
        m_reservedProfiles.remove(taskId);
        return;
    }
    m_reservedProfiles.insert(taskId, profileId);
    m_router.setBusyDelta(profileId, 1);
}

void OrchestratorEngine::releaseTaskProfile(const QString &taskId)
{
    const QString prev = m_reservedProfiles.take(taskId);
    if (!prev.isEmpty())
        m_router.setBusyDelta(prev, -1);
}

void OrchestratorEngine::closeTask(const QString &taskId)
{
    QTimer::singleShot(0, this, [this, taskId]() {
        const TaskRecord *t = m_graph.find(taskId);
        const QString pk = m_taskPoolKeys.take(taskId);
        const bool keepWarmSlot = pk.startsWith(QLatin1String("slot-"))
                && m_cfg.rsi.enabled && m_cfg.rsi.warmSlots
                && !m_finished && !m_stopRequested
                && t && (t->status == QLatin1String("completed") || t->status == QLatin1String("failed"))
                && m_pool.isWarm(pk) && !m_pool.isBusy(pk);
        if (!keepWarmSlot) {
            if (!pk.isEmpty())
                m_pool.evict(pk);
            m_pool.evictPrefix(taskId + QLatin1Char('|'));
        }
        m_slotWaiters.remove(taskId);
        workspace::Slot sl = m_taskSlots.take(taskId);
        if (keepWarmSlot && sl.valid()) {
            m_idleWarmSlots.insert(sl.number, sl);
            retrySlotWaiters();
            return;
        }
        util::runInWorker(this, [slot = sl, saved = t ? t->headCommit : QString()]() {
            workspace::releaseSlot(slot, saved);
            return 0;
        }, [this](int) { retrySlotWaiters(); });
    });
}

QString OrchestratorEngine::taskSystemPrompt(const TaskRecord &t) const
{
    QString s = QStringLiteral("Você é um agente nativo executando a tarefa \"%1\" (papel \"%2\", id `%3`) "
                               "dentro de um grafo orquestrado pelo Zabot.\n"
                               "Meta global do run: %4\n")
            .arg(t.title, t.role, t.taskId, m_state.goal);
    if (t.role == QLatin1String("review"))
        s += QStringLiteral("MODO REVISÃO: não edite arquivos. Revise criticamente o código e as mudanças das dependências e aponte problemas concretos.\n");
    else
        s += QStringLiteral("Você está em uma cópia temporária só sua. Faça as alterações mínimas e corretas e termine com um resumo curto em PT-BR.\n"
                            "Não faça commit, branch nem push: o `.git` é só leitura e o Zabot recolhe os arquivos quando você termina.\n");
    if (m_cfg.rsi.enabled && !m_opts.conversation) {
        s += QStringLiteral("CICLO RSI: métrica `%1` (%2%3). Melhor atual: %4. ")
                .arg(m_cfg.metricCommand,
                     m_cfg.metricDirection == goals::Direction::Minimize ? QStringLiteral("minimizar") : QStringLiteral("maximizar"),
                     m_cfg.metricTarget ? QStringLiteral(", alvo ") + QString::number(*m_cfg.metricTarget, 'g', 10) : QString(),
                     m_state.bestMetric ? QString::number(*m_state.bestMetric, 'g', 10) : QStringLiteral("—"));
        if (!m_cfg.rsi.protectedPaths.isEmpty())
            s += QStringLiteral("NUNCA altere os caminhos protegidos: %1. ").arg(m_cfg.rsi.protectedPaths.join(QStringLiteral(", ")));
        if (!m_cfg.verifyCommand.isEmpty())
            s += QStringLiteral("A verificação `%1` e a métrica rodam sem rede após o seu turno. ").arg(m_cfg.verifyCommand);
        if (t.role != QLatin1String("review"))
            s += QStringLiteral("Orçamento de medição: rode o comando de métrica no máximo 2 vezes e encerre o turno assim que tiver uma solução válida; não continue microbenchmarkando nem testando variantes depois disso.");
        s += QLatin1Char('\n');
    }
    return s;
}

QString OrchestratorEngine::taskUserPrompt(const TaskRecord &t) const
{
    QString s = t.prompt + QLatin1Char('\n');
    if (!t.dependsOn.isEmpty()) {
        s += QStringLiteral("\n## Contexto das dependências concluídas\n");
        for (const QString &depId : t.dependsOn) {
            if (const TaskRecord *d = m_graph.find(depId)) {
                s += QStringLiteral("- `%1` (%2): `%3` · %4\n")
                        .arg(d->taskId, d->title, d->branchRef, d->summary.left(600));
            }
        }
    }
    if (m_cfg.rsi.enabled && !m_opts.conversation && t.role != QLatin1String("review")) {
        int softS = m_cfg.rsi.softTimeoutS > 0
                ? qMin(m_cfg.turnTimeoutS, m_cfg.rsi.softTimeoutS) : m_cfg.turnTimeoutS;
        if (t.budget.maxMinutes > 0)
            softS = qMin(softS, t.budget.maxMinutes * 60);
        s += QStringLiteral("\n## Orçamento de medição RSI (obrigatório)\n"
                            "Rode o comando de métrica no máximo 2 vezes e encerre o turno assim que tiver uma solução correta e válida; "
                            "não continue microbenchmarkando nem iterando micro-otimizações depois disso. "
                            "O Zabot mede e verifica de novo após o seu turno. "
                            "Limite efetivo deste turno: %1 s; entregue uma solução válida antes desse prazo.\n").arg(softS);
    }
    return s;
}

void OrchestratorEngine::runTaskAgent(const QString &taskId, const QString &prompt)
{
    TaskRecord *t = m_graph.find(taskId);
    if (!t || t->isTerminal())
        return;
    const router::ProfileEntry *entry = m_router.profile(t->assignedProfile);
    if (!entry) {
        failTask(taskId, QStringLiteral("Perfil %1 não encontrado.").arg(t->assignedProfile));
        return;
    }
    const hub::Principal p = m_taskPrincipals.value(taskId);
    const QString assignedEffort = m_taskEfforts.value(taskId);
    const QString taskPoolKey = assignedEffort.isEmpty()
        ? QStringLiteral("%1|%2").arg(taskId, t->assignedProfile)
        : QStringLiteral("%1|%2|%3").arg(taskId, t->assignedProfile, assignedEffort);
    QString poolKey = taskPoolKey;
    bool freshOnWarmSlot = false;
    const QString prevKey = m_taskPoolKeys.value(taskId);
    const bool prevMatchesProfile = !prevKey.isEmpty()
            && (prevKey.startsWith(QLatin1String("slot-"))
                ? prevKey.section(QLatin1Char('|'), 1, 1) == t->assignedProfile
                : (prevKey == QStringLiteral("%1|%2").arg(taskId, t->assignedProfile)
                   || prevKey.startsWith(QStringLiteral("%1|%2|").arg(taskId, t->assignedProfile))));
    if (prevMatchesProfile && !m_pool.isBusy(prevKey)) {
        // Keep repair / follow-up turns attached to the same task session.
        poolKey = prevKey;
    } else if (m_cfg.rsi.enabled && m_cfg.rsi.warmSlots && !m_opts.conversation
               && m_opts.toolsFolder.isEmpty()
               && m_taskSlots.contains(taskId) && m_taskSlots.value(taskId).number > 0) {
        const QString slotKey = QStringLiteral("slot-%1|%2")
                .arg(m_taskSlots.value(taskId).number)
                .arg(t->assignedProfile);
        if (!m_pool.isBusy(slotKey)) {
            poolKey = slotKey;
            freshOnWarmSlot = (t->attempts == 1 && t->verifyAttempts == 0);
        }
    }
    m_taskPoolKeys.insert(taskId, poolKey);
    t->warmStart = m_pool.isWarm(poolKey);
    m_bus.setRecipientState(p.principalId, t->warmStart, true);

    pool::SessionConfig sc;
    sc.key = poolKey;
    sc.freshSession = freshOnWarmSlot;
    sc.profile = entry->profile;
    if (!assignedEffort.isEmpty() && (sc.profile.effort.isEmpty() || sc.profile.effort == QLatin1String("auto")))
        sc.profile.effort = assignedEffort;
    sc.cwd = t->worktreePath;
    sc.logPath = m_runDir + QStringLiteral("/logs/task-%1-%2.log").arg(taskId, t->assignedProfile);
    sc.systemPrompt = taskSystemPrompt(*t);
    sc.allowPermissions = m_cfg.allowPermissions;
    const bool readOnly = t->role == QLatin1String("review") || t->workspaceMode == QLatin1String("readonly");
    sc.sandbox = buildSandbox(entry->profile, t->worktreePath, false, readOnly);
    sc.mayWrite = [this, readOnly, wt = QDir::cleanPath(t->worktreePath),
                   git = QDir::cleanPath(t->worktreePath + QStringLiteral("/.git"))](const QString &path, QString *reason) {
        if (readOnly) {
            *reason = QStringLiteral("esta tarefa só lê");
            return false;
        }
        const QString clean = QDir::cleanPath(path);
        if (clean == git || clean.startsWith(git + QLatin1Char('/'))) {
            *reason = QStringLiteral("o .git é só leitura");
            return false;
        }
        if (m_cfg.rsi.enabled && clean.startsWith(wt + QLatin1Char('/'))) {
            const QString rel = clean.mid(wt.size() + 1);
            if (isProtectedPath(rel)) {
                *reason = QStringLiteral("caminho protegido do ciclo RSI");
                return false;
            }
        }
        return true;
    };
    addSessionEnvironment(sc, p);
    sc.mcpServerName = QStringLiteral("hub");
    sc.mcpTools = hub::HubServer::toolSchemasForScopes(p.scopes);
    sc.mcpInstructions = QStringLiteral("Ferramentas do hub do Zabot para comunicação e artefatos da tarefa.");
    sc.mcpServerFactory = [this, p](const QJsonObject &caps) {
        return m_hub.mcpServersForAgent(p, caps, m_opts.zabotctlPath);
    };
    sc.onToolCall = [this, p](const QString &name, const QJsonObject &args,
                              std::function<void(bool, const QString &, const QJsonObject &)> reply) {
        m_hub.dispatch(p, name, args, std::move(reply));
    };
    sc.onToolActivity = [this, taskId](const QVariantMap &tool) {
        emit toolActivity(taskId, tool.value("title").toString(), tool.value("status").toString());
        emit toolDetails(taskId, tool);
    };

    const QString profileId = t->assignedProfile;
    qint64 timeoutS = t->budget.maxMinutes > 0 ? qint64(t->budget.maxMinutes) * 60 : qint64(m_cfg.turnTimeoutS);
    if (m_cfg.rsi.enabled && m_cfg.rsi.softTimeoutS > 0)
        timeoutS = qMin<qint64>(timeoutS, m_cfg.rsi.softTimeoutS);
    const qint64 timeoutMs64 = timeoutS * 1000;
    const int timeoutMs = int(qBound<qint64>(1000, timeoutMs64, 2147483647LL));
    int stepBudget = m_cfg.maxToolCalls;
    if (m_cfg.rsi.enabled && !m_opts.conversation && t->role != QLatin1String("review")
        && t->workspaceMode == QLatin1String("new") && m_cfg.rsi.workerMaxToolCalls > 0) {
        stepBudget = stepBudget > 0 ? qMin(stepBudget, m_cfg.rsi.workerMaxToolCalls)
                                    : m_cfg.rsi.workerMaxToolCalls;
    }
    m_pool.runTurn(sc, prompt, timeoutMs, stepBudget,
                   [this, taskId, profileId](const pool::TurnResult &r) {
        if (r.ok()) {
            m_router.recordSuccess(profileId, r.firstTextMs, r.durationMs);
            if (TaskRecord *rt = m_graph.find(taskId)) {
                m_router.scoringEngine().recordLocalEffortOutcome(profileId, rt->role, m_taskEfforts.value(taskId), true, false, false, 0, r.durationMs);
                if (m_outcomeSink) {
                    const auto *pe = m_router.profile(profileId);
                    m_outcomeSink(profileId, pe ? pe->profile.agent : rt->assignedAgent, r.model,
                                  rt->role, m_taskEfforts.value(taskId), true, false, false, 0, r.durationMs);
                }
            }
        } else if (r.kind != pool::TurnResult::Kind::Cancelled) {
            m_router.recordFailure(profileId, r.kind == pool::TurnResult::Kind::Quota, r.error);
            if (TaskRecord *rt = m_graph.find(taskId)) {
                m_router.scoringEngine().recordLocalEffortOutcome(profileId, rt->role, m_taskEfforts.value(taskId), false, false, false, 0, r.durationMs);
                if (m_outcomeSink) {
                    const auto *pe = m_router.profile(profileId);
                    m_outcomeSink(profileId, pe ? pe->profile.agent : rt->assignedAgent, r.model,
                                  rt->role, m_taskEfforts.value(taskId), false, false, false, 0, r.durationMs);
                }
            }
        }
        onTaskTurn(taskId, r);
    });
}

void OrchestratorEngine::onTaskTurn(const QString &taskId, const pool::TurnResult &r)
{
    if (m_finished)
        return;
    TaskRecord *t = m_graph.find(taskId);
    if (!t || t->isTerminal())
        return;
    m_bus.setRecipientState(t->principalId, true, false);
    t->usage = r.metrics();
    if (m_cfg.rsi.enabled && !m_opts.conversation) {
        const auto usage = runs::turnUsage(r.usage, t->assignedAgent, r.model, r.durationMs,
                                           t->attempts > 1 || t->verifyAttempts > 0);
        runs::accumulate(m_waveUsage, usage);
        runs::accumulate(m_state.usage, usage);
        event("orchestration.rsi_turn_measured", "task:" + taskId,
              {{"task_id", taskId}, {"wave", t->wave}, {"profile", t->assignedProfile}, {"usage", usage}});
        persist();
    }
    t->updatedAtMs = nowMs();
    event(QStringLiteral("orchestration.turn_recorded"), QStringLiteral("task:%1").arg(taskId),
          QJsonObject{ { "task_id", taskId }, { "session_id", QStringLiteral("%1|%2").arg(taskId, t->assignedProfile) },
                       { "turn_number", t->attempts }, { "tokens", r.usage } });

    if (m_stopRequested || r.kind == pool::TurnResult::Kind::Cancelled) {
        failTask(taskId, QStringLiteral("Cancelado pelo responsável."));
        return;
    }
    if (!r.ok()) {
        auto retryOrFail = [this, taskId, r]() {
            TaskRecord *cur = m_graph.find(taskId);
            if (!cur || cur->isTerminal() || m_finished || m_stopRequested)
                return;
            // Retry once on another profile when available (failover).
            if (cur->attempts < 2) {
                const QString alt = m_opts.firstChoiceOnly.contains(cur->role)
                        ? QString()
                        : m_router.select({ cur->role, int(cur->seq) + cur->attempts, {}, { cur->assignedProfile }, {}, {}, router::Strategy::Failover });
                if (!alt.isEmpty()) {
                    event(QStringLiteral("agents.failed_over"), QStringLiteral("task:%1").arg(taskId),
                          QJsonObject{ { "task_id", taskId }, { "from_agent", cur->assignedProfile },
                                       { "to_agent", alt }, { "reason", r.error } });
                    cur->assignedProfile = alt;
                    cur->assignedAgent = m_router.profile(alt)->profile.agent;
                    reserveTaskProfile(taskId, alt);
                    ++cur->attempts;
                    runTaskAgent(taskId, taskUserPrompt(*cur));
                    return;
                }
            }
            failTask(taskId, r.error.isEmpty() ? QString::fromLatin1(pool::TurnResult::kindName(r.kind)) : r.error);
        };
        if (m_cfg.rsi.enabled && !m_opts.conversation
            && r.kind == pool::TurnResult::Kind::Timeout
            && t->workspaceMode == QLatin1String("new")
            && t->role != QLatin1String("review")
            && !t->worktreePath.isEmpty()) {
            const QString wt = t->worktreePath;
            const QString taskSummary = r.text.trimmed().left(2000);
            const qint64 durationMs = r.durationMs;
            const bool budgetExceeded = r.stepBudgetExceeded;
            util::runInWorker(this, [wt]() {
                const util::CommandResult st = util::git(wt, { QStringLiteral("status"), QStringLiteral("--porcelain"),
                                                               QStringLiteral("--untracked-files=all") });
                if (!st.ok())
                    return false;
                for (const QString &line : st.text().split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                    if (line.size() < 4)
                        continue;
                    const QString rel = line.mid(3);
                    if (rel.contains(QLatin1String("__pycache__/")) || rel.endsWith(QLatin1String(".pyc"))
                        || rel.endsWith(QLatin1String(".pyo")))
                        continue;
                    return true;
                }
                return false;
            }, [this, taskId, taskSummary, durationMs, budgetExceeded, retryOrFail](bool dirty) {
                TaskRecord *cur = m_graph.find(taskId);
                if (m_finished || m_stopRequested || !cur || cur->isTerminal())
                    return;
                if (!dirty) {
                    retryOrFail();
                    return;
                }
                cur->summary = taskSummary.isEmpty()
                        ? QStringLiteral("Tempo limite do turno; trabalho parcial preservado e avaliado.")
                        : taskSummary;
                event(QStringLiteral("orchestration.rsi_timeout_salvaged"), QStringLiteral("task:%1").arg(taskId),
                      QJsonObject{ { "task_id", taskId }, { "duration_ms", double(durationMs) },
                                   { "step_budget_exceeded", budgetExceeded } });
                say(QStringLiteral("  ↻ %1: tempo limite do turno; trabalho parcial preservado e será avaliado.").arg(taskId));
                finalizeWriteTask(taskId);
            });
            return;
        }
        retryOrFail();
        return;
    }
    t->summary = r.text.trimmed().left(2000);
    if (t->workspaceMode != QLatin1String("new") || t->role == QLatin1String("review")) {
        completeTask(taskId, t->summary);
        return;
    }
    finalizeWriteTask(taskId);
}

void OrchestratorEngine::finalizeWriteTask(const QString &taskId)
{
    TaskRecord *t = m_graph.find(taskId);
    if (!t || t->isTerminal())
        return;
    t->substatus = QStringLiteral("integrating");

    auto continueAfterScrub = [this, taskId]() {
        TaskRecord *rec0 = m_graph.find(taskId);
        if (!rec0 || rec0->isTerminal())
            return;
        // Under the prefix of the run, so that whoever cleans the run or the session finds it.
        const QString cpRef = m_opts.refPrefix + QStringLiteral("/cp/%1/%2").arg(taskId).arg(rec0->attempts);
        workspace::WorktreeManager::verifyGitLink(m_state.repoRoot, rec0->worktreePath);
        workspace::CheckpointService::createCheckpoint(this, rec0->worktreePath, cpRef,
                                                       QStringLiteral("zabot checkpoint %1 turn %2").arg(taskId).arg(rec0->attempts),
                                                       [this, taskId, cpRef](bool cpOk, const QString &cpCommit, const QString &) {
            TaskRecord *rec = m_graph.find(taskId);
            if (!rec || rec->isTerminal())
                return;
            if (cpOk) {
                rec->lastCheckpointRef = cpRef;
                event(QStringLiteral("workspaces.checkpoint_created"), QStringLiteral("task:%1").arg(taskId),
                      QJsonObject{ { "checkpoint_id", cpRef }, { "revision", cpCommit }, { "turn_number", rec->attempts } });
            }
            auto runCommit = [this, taskId]() {
                TaskRecord *rc = m_graph.find(taskId);
                if (!rc || rc->isTerminal())
                    return;
                workspace::WorktreeManager::commitAll(this, rc->worktreePath,
                                                      QStringLiteral("zabot(%1): %2").arg(taskId, rc->title),
                                                      [this, taskId](bool ok, bool hasChanges, const QString &commit, const QString &err) {
                    TaskRecord *r2 = m_graph.find(taskId);
                    if (!r2 || r2->isTerminal())
                        return;
                    if (!ok) {
                        failTask(taskId, QStringLiteral("Falha ao commitar alterações: %1").arg(err));
                        return;
                    }
                    r2->headCommit = commit;
                    // The slot goes to another task later: a ref, which `git branch` does not list, keeps the commit.
                    goals::git::run(this, m_state.repoRoot, { QStringLiteral("update-ref"), r2->branchRef, commit }, [](const goals::ProcessResult &) {});
                    auto afterVerify = [this, taskId, hasChanges](bool vok, const QString &vout) {
                        TaskRecord *r3 = m_graph.find(taskId);
                        if (!r3 || r3->isTerminal())
                            return;
                        r3->verified = vok;
                        if (r3->verify && !m_cfg.verifyCommand.isEmpty()) {
                            m_router.scoringEngine().recordLocalEffortOutcome(r3->assignedProfile, r3->role,
                                                                              m_taskEfforts.value(taskId),
                                                                              true, true, vok, r3->verifyAttempts);
                            if (m_outcomeSink) {
                                const auto *pe = m_router.profile(r3->assignedProfile);
                                m_outcomeSink(r3->assignedProfile, r3->assignedAgent, pe ? pe->profile.model : QString(),
                                              r3->role, m_taskEfforts.value(taskId), true, true, vok, r3->verifyAttempts, 0);
                            }
                        }
                        if (!vok) {
                            if (r3->verifyAttempts < m_cfg.verifyRetries) {
                                ++r3->verifyAttempts;
                                r3->substatus = QStringLiteral("running");
                                if (m_cfg.autoEnabled && m_cfg.autoConfig.cascade
                                    && r3->verifyAttempts <= m_cfg.autoConfig.cascadeMaxSteps) {
                                    const QString prevEffort = m_taskEfforts.value(taskId);
                                    const router::RoutingDecision esc = m_router.selectEscalation(
                                        r3->role, r3->assignedProfile, {}, 0, prevEffort);
                                    if (esc.found) {
                                        const QString prevProfile = r3->assignedProfile;
                                        r3->assignedProfile = esc.selectedProfile;
                                        r3->assignedAgent = esc.selectedAgent;
                                        reserveTaskProfile(taskId, esc.selectedProfile);
                                        m_taskEfforts.insert(taskId, esc.selectedEffort);
                                        if (const router::ProfileEntry *pe = m_router.profile(esc.selectedProfile))
                                            r3->assignedAccount = pe->account;
                                        event(QStringLiteral("router.escalated"), QStringLiteral("task:%1").arg(taskId),
                                              QJsonObject{ { "task_id", taskId },
                                                           { "from_profile", prevProfile },
                                                           { "to_profile", esc.selectedProfile },
                                                           { "from_effort", prevEffort },
                                                           { "to_effort", esc.selectedEffort },
                                                           { "role", r3->role },
                                                           { "to_q_eff", esc.qEff },
                                                           { "reason", esc.reason } });
                                        event(QStringLiteral("router.decision_recorded"), QStringLiteral("task:%1").arg(taskId), esc.toJson());
                                        say(QStringLiteral("  tarefa %1: escalonada de %2@%3 para %4@%5 após falha na verificação.")
                                                    .arg(taskId, prevProfile, prevEffort, esc.selectedProfile, esc.selectedEffort));
                                    }
                                }
                                say(QStringLiteral("  tarefa %1: verificação falhou; tentativa de conserto %2/%3.")
                                            .arg(taskId).arg(r3->verifyAttempts).arg(m_cfg.verifyRetries));
                                runTaskAgent(taskId, QStringLiteral("A verificação `%1` falhou com a saída abaixo. Corrija mantendo o objetivo da tarefa.\n```\n%2\n```")
                                                     .arg(m_cfg.verifyCommand, tailText(vout, 4000)));
                                return;
                            }
                            failTask(taskId, QStringLiteral("Verificação falhou após %1 tentativa(s): %2")
                                                     .arg(r3->verifyAttempts).arg(tailText(vout, 500)));
                            return;
                        }
                        // Earlier turns of the task may have committed: compare with its base, not only with the last turn.
                        if (!hasChanges && r3->headCommit == r3->baseRev) {
                            if (m_cfg.rsi.enabled && !m_opts.conversation) {
                                r3->metricOutcome = QStringLiteral("no_changes");
                                RsiRecord rr;
                                rr.wave = r3->wave;
                                rr.taskId = taskId;
                                rr.rev = r3->headCommit;
                                rr.profile = r3->assignedProfile;
                                rr.effort = m_taskEfforts.value(taskId);
                                rr.bestAfter = m_state.bestMetric;
                                rr.outcome = QStringLiteral("no_changes");
                                rr.timestampMs = nowMs();
                                recordRsiEvent(rr);
                                event(QStringLiteral("orchestration.rsi_candidate_evaluated"),
                                      QStringLiteral("task:%1").arg(taskId),
                                      QJsonObject{ { "task_id", taskId }, { "wave", rr.wave }, { "outcome", "no_changes" } });
                            }
                            completeTask(taskId, r3->summary);
                            return;
                        }
                        if (!m_cfg.autoIntegrate) {
                            completeTask(taskId, r3->summary);
                            return;
                        }
                        workspace::WorktreeManager::diffStat(this, m_state.repoRoot, r3->baseRev, r3->headCommit,
                                                             [this, taskId](bool, const QString &stat) {
                            TaskRecord *r4 = m_graph.find(taskId);
                            if (!r4 || r4->isTerminal())
                                return;
                            r4->diffStat = stat;
                            if (m_cfg.rsi.enabled && !m_opts.conversation
                                && m_cfg.rsi.selectionMode == QLatin1String("best_candidate")
                                && !m_cfg.metricCommand.isEmpty()) {
                                r4->substatus = QStringLiteral("measuring");
                                runMetricSamples(r4->worktreePath, m_cfg.rsi.samples, QStringLiteral("task-") + taskId,
                                                 [this, taskId](bool mok, std::optional<double> mval, const QList<double> &, const QString &merr) {
                                    TaskRecord *r5 = m_graph.find(taskId);
                                    if (!r5 || r5->isTerminal() || m_finished || m_stopRequested)
                                        return;
                                    if (!mok || !mval) {
                                        r5->metricOutcome = QStringLiteral("metric_failed");
                                        ++m_state.rsiDiscarded;
                                        RsiRecord rr;
                                        rr.wave = r5->wave;
                                        rr.taskId = taskId;
                                        rr.rev = r5->headCommit;
                                        rr.profile = r5->assignedProfile;
                                        rr.effort = m_taskEfforts.value(taskId);
                                        rr.bestAfter = m_state.bestMetric;
                                        rr.outcome = QStringLiteral("metric_failed");
                                        rr.reason = merr;
                                        rr.timestampMs = nowMs();
                                        recordRsiEvent(rr);
                                        event(QStringLiteral("orchestration.rsi_candidate_evaluated"),
                                              QStringLiteral("task:%1").arg(taskId),
                                              QJsonObject{ { "task_id", taskId }, { "wave", rr.wave },
                                                           { "outcome", "metric_failed" }, { "reason", merr } });
                                        say(QStringLiteral("  ○ %1 descartada: falha na métrica (%2)").arg(taskId, merr.left(120)));
                                        completeTask(taskId, r5->summary + QStringLiteral("\n[Métrica falhou: %1]").arg(merr.left(200)));
                                        return;
                                    }
                                    r5->metric = *mval;
                                    m_rsiProposalQueue.append(RsiProposal{ taskId, r5->headCommit, r5->baseRev, *mval });
                                    drainRsiProposalQueue();
                                });
                                return;
                            }
                            integrateTask(taskId, 0);
                        });
                    };
                    if (r2->verify && !m_cfg.verifyCommand.isEmpty())
                        runVerify(taskId, r2->worktreePath, afterVerify);
                    else
                        afterVerify(true, QString());
                });
            };
            // On repair turns, collapse prior failed task commits onto baseRev so HEAD~1 in verify scripts
            // always points to the pre-task base commit (ADR-0027).
            if (!rec->baseRev.isEmpty() && !rec->headCommit.isEmpty() && rec->headCommit != rec->baseRev) {
                goals::git::run(this, rec->worktreePath,
                                { QStringLiteral("reset"), QStringLiteral("--soft"), rec->baseRev },
                                [runCommit](const goals::ProcessResult &) { runCommit(); });
            } else {
                runCommit();
            }
        });
    };

    if (m_cfg.rsi.enabled && !m_opts.conversation) {
        scrubProtectedPaths(t->worktreePath, t->baseRev, [this, taskId, continueAfterScrub](bool, const QStringList &reverted, const QString &) {
            TaskRecord *rec = m_graph.find(taskId);
            if (!rec || rec->isTerminal())
                return;
            if (!reverted.isEmpty()) {
                event(QStringLiteral("orchestration.protected_reverted"),
                      QStringLiteral("task:%1").arg(taskId),
                      QJsonObject{ { "task_id", taskId }, { "paths", QJsonArray::fromStringList(reverted) } });
                say(QStringLiteral("  ! %1: caminhos protegidos revertidos: %2")
                            .arg(taskId, reverted.join(QStringLiteral(", "))));
            }
            if (!m_cfg.rsi.rejectBinaryFiles) {
                continueAfterScrub();
                return;
            }
            hasBinaryChanges(rec->worktreePath, rec->baseRev, [this, taskId, continueAfterScrub](bool hasBin, const QStringList &files) {
                TaskRecord *r2 = m_graph.find(taskId);
                if (!r2 || r2->isTerminal())
                    return;
                if (hasBin) {
                    r2->metricOutcome = QStringLiteral("binary_rejected");
                    ++m_state.rsiDiscarded;
                    RsiRecord rr;
                    rr.wave = r2->wave;
                    rr.taskId = taskId;
                    rr.rev = r2->baseRev;
                    rr.profile = r2->assignedProfile;
                    rr.effort = m_taskEfforts.value(taskId);
                    rr.bestAfter = m_state.bestMetric;
                    rr.outcome = QStringLiteral("binary_rejected");
                    rr.reason = QStringLiteral("arquivos binários: ") + files.join(QStringLiteral(", "));
                    rr.timestampMs = nowMs();
                    recordRsiEvent(rr);
                    event(QStringLiteral("orchestration.rsi_candidate_evaluated"),
                          QStringLiteral("task:%1").arg(taskId),
                          QJsonObject{ { "task_id", taskId }, { "wave", rr.wave },
                                       { "outcome", "binary_rejected" }, { "files", QJsonArray::fromStringList(files) } });
                    say(QStringLiteral("  ○ %1 descartada: arquivo binário rejeitado (%2)").arg(taskId, files.join(QStringLiteral(", "))));
                    completeTask(taskId, r2->summary + QStringLiteral("\n[Descartada: arquivo binário não permitido]"));
                    return;
                }
                continueAfterScrub();
            });
        });
        return;
    }
    continueAfterScrub();
}

bool OrchestratorEngine::isProtectedPath(const QString &relPath) const
{
    QString norm = relPath;
    while (norm.startsWith(QLatin1String("./")))
        norm.remove(0, 2);
    if (norm.isEmpty())
        return false;
    for (const QString &raw : std::as_const(m_cfg.rsi.protectedPaths)) {
        QString pat = raw.trimmed();
        while (pat.startsWith(QLatin1String("./")))
            pat.remove(0, 2);
        const bool isDir = pat.endsWith(QLatin1Char('/'));
        while (pat.endsWith(QLatin1Char('/')))
            pat.chop(1);
        if (pat.isEmpty())
            continue;
        if (norm == pat || norm.startsWith(pat + QLatin1Char('/')))
            return true;
        if (isDir && norm == pat)
            return true;
    }
    return false;
}

void OrchestratorEngine::scrubProtectedPaths(const QString &worktreePath, const QString &baseRev,
                                             std::function<void(bool, const QStringList &, const QString &)> done)
{
    if (m_cfg.rsi.protectedPaths.isEmpty()) {
        done(true, {}, {});
        return;
    }
    const QStringList prot = m_cfg.rsi.protectedPaths;
    auto matches = [prot](const QString &relPath) {
        QString norm = relPath;
        while (norm.startsWith(QLatin1String("./")))
            norm.remove(0, 2);
        for (const QString &raw : prot) {
            QString pat = raw.trimmed();
            while (pat.startsWith(QLatin1String("./")))
                pat.remove(0, 2);
            while (pat.endsWith(QLatin1Char('/')))
                pat.chop(1);
            if (!pat.isEmpty() && (norm == pat || norm.startsWith(pat + QLatin1Char('/'))))
                return true;
        }
        return false;
    };
    struct ScrubRes { bool ok = true; QStringList reverted; QString error; };
    util::runInWorker(this, [worktreePath, baseRev, matches]() {
        ScrubRes res;
        const util::CommandResult st = util::git(worktreePath, { QStringLiteral("status"), QStringLiteral("--porcelain"), QStringLiteral("-z") });
        if (!st.ok()) {
            res.ok = false;
            res.error = st.failure();
            return res;
        }
        const QByteArray raw = st.out;
        QList<QByteArray> parts = raw.split('\0');
        for (int i = 0; i < parts.size(); ++i) {
            const QByteArray item = parts.at(i);
            if (item.size() < 4)
                continue;
            const QByteArray statusCode = item.left(2);
            const QString rel = QString::fromUtf8(item.mid(3));
            QString extraRel;
            if ((statusCode.contains('R') || statusCode.contains('C')) && i + 1 < parts.size())
                extraRel = QString::fromUtf8(parts.at(++i));
            auto revertOne = [&](const QString &p) {
                if (!matches(p))
                    return;
                const util::CommandResult inBase = util::git(worktreePath, { QStringLiteral("cat-file"), QStringLiteral("-e"), baseRev + QLatin1Char(':') + p });
                if (inBase.ok()) {
                    util::git(worktreePath, { QStringLiteral("checkout"), baseRev, QStringLiteral("--"), p });
                } else {
                    util::git(worktreePath, { QStringLiteral("reset"), QStringLiteral("--"), p });
                    const QString cleanWt = QDir::cleanPath(worktreePath);
                    const QString abs = QDir::cleanPath(cleanWt + QLatin1Char('/') + p);
                    if (abs.startsWith(cleanWt + QLatin1Char('/'))) {
                        const QFileInfo fi(abs);
                        if (fi.isDir() && !fi.isSymLink())
                            QDir(abs).removeRecursively();
                        else
                            QFile::remove(abs);
                    }
                }
                if (!res.reverted.contains(p))
                    res.reverted << p;
            };
            revertOne(rel);
            if (!extraRel.isEmpty())
                revertOne(extraRel);
        }
        return res;
    }, [done](const ScrubRes &r) { done(r.ok, r.reverted, r.error); });
}

void OrchestratorEngine::hasBinaryChanges(const QString &worktreePath, const QString &baseRev,
                                          std::function<void(bool, const QStringList &)> done)
{
    struct BinRes { bool hasBinary = false; QStringList files; };
    util::runInWorker(this, [worktreePath, baseRev]() {
        auto isEphemeralCache = [](const QString &rel) {
            return rel.contains(QLatin1String("__pycache__/"))
                   || rel.endsWith(QLatin1String(".pyc"))
                   || rel.endsWith(QLatin1String(".pyo"))
                   || rel.contains(QLatin1String(".pytest_cache/"));
        };
        BinRes res;
        const util::CommandResult diff = util::git(worktreePath, { QStringLiteral("diff"), QStringLiteral("--numstat"), baseRev });
        if (diff.ok()) {
            for (const QString &line : diff.text().split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                if (line.startsWith(QLatin1String("-\t-\t"))) {
                    const QString rel = line.mid(4).trimmed();
                    if (!isEphemeralCache(rel))
                        res.files << rel;
                }
            }
        }
        const util::CommandResult untracked = util::git(worktreePath, { QStringLiteral("ls-files"), QStringLiteral("--others"), QStringLiteral("--exclude-standard"), QStringLiteral("-z") });
        if (untracked.ok()) {
            for (const QByteArray &entry : untracked.out.split('\0')) {
                if (entry.isEmpty())
                    continue;
                const QString rel = QString::fromUtf8(entry);
                if (isEphemeralCache(rel))
                    continue;
                QFile f(worktreePath + QLatin1Char('/') + rel);
                if (f.open(QIODevice::ReadOnly)) {
                    const QByteArray head = f.read(8192);
                    if (head.contains('\0'))
                        res.files << rel;
                }
            }
        }
        res.hasBinary = !res.files.isEmpty();
        return res;
    }, [done](const BinRes &r) { done(r.hasBinary, r.files); });
}

void OrchestratorEngine::runVerify(const QString &taskId, const QString &cwd,
                                   std::function<void(bool, const QString &)> done)
{
    QString program = QStringLiteral("/bin/sh");
    QStringList args{ QStringLiteral("-c"), m_cfg.verifyCommand };
    QProcessEnvironment env = commandEnv();
    env.insert(QStringLiteral("ZABOT_TASK_ID"), taskId);
    const goals::SandboxPolicy pol = buildSandbox({}, cwd, true);
    if (pol.enabled)
        goals::sandbox::wrap(pol, env, &program, &args);
    goals::ProcessTask::Options o;
    o.program = program;
    o.args = args;
    o.cwd = cwd;
    o.timeoutMs = m_cfg.verifyTimeoutS * 1000;
    o.env = env;
    o.logPath = m_runDir + QStringLiteral("/logs/verify-%1.log").arg(taskId);
    goals::ProcessTask::start(this, o, [done](const goals::ProcessResult &r) {
        done(r.ok(), QString::fromUtf8(r.output));
    });
}

void OrchestratorEngine::integrateTask(const QString &taskId, int casAttempt)
{
    TaskRecord *t = m_graph.find(taskId);
    if (!t || t->isTerminal())
        return;
    if (m_opts.conversation) {
        bringToFolder(taskId);
        return;
    }
    const QString expectedRev = m_state.targetRev;
    event(QStringLiteral("workspaces.merge_intended"), QStringLiteral("task:%1").arg(taskId),
          QJsonObject{ { "operation_id", QStringLiteral("%1-%2").arg(taskId).arg(casAttempt) },
                       { "target_ref", m_state.targetRef }, { "expected_target_rev", expectedRev },
                       { "new_rev", t->headCommit } });
    workspace::MergeService::mergeCas(this, m_state.repoRoot, m_state.targetRef, expectedRev,
                                      t->baseRev, t->headCommit,
                                      QStringLiteral("zabot merge(%1): %2").arg(taskId, t->title),
                                      [this, taskId, casAttempt](const workspace::MergeResult &mr) {
        TaskRecord *rec = m_graph.find(taskId);
        if (!rec || rec->isTerminal())
            return;
        if (mr.status == workspace::MergeResult::Status::CasConflict && casAttempt < 3) {
            integrateTask(taskId, casAttempt + 1);
            return;
        }
        if (mr.status != workspace::MergeResult::Status::Merged) {
            event(QStringLiteral("workspaces.merge_settled"), QStringLiteral("task:%1").arg(taskId),
                  QJsonObject{ { "operation_id", QStringLiteral("%1-%2").arg(taskId).arg(casAttempt) },
                               { "status", mr.status == workspace::MergeResult::Status::Conflict ? "conflict" : "failed" } });
            failTask(taskId, QStringLiteral("Falha no merge CAS (%1): %2")
                                     .arg(mr.status == workspace::MergeResult::Status::Conflict ? "conflito" : "erro",
                                          mr.message.left(500)));
            return;
        }
        rec->mergedCommit = mr.newCommit;
        m_state.targetRev = mr.newCommit;
        event(QStringLiteral("workspaces.merge_settled"), QStringLiteral("task:%1").arg(taskId),
              QJsonObject{ { "operation_id", QStringLiteral("%1-%2").arg(taskId).arg(casAttempt) },
                           { "status", "merged" } });
        updateIntegrationCheckout(mr.newCommit, [this, taskId](bool, const QString &) {
            if (TaskRecord *r2 = m_graph.find(taskId))
                completeTask(taskId, r2->summary);
        });
    });
}

void OrchestratorEngine::bringToFolder(const QString &taskId)
{
    afterFolderWork([this, taskId](std::function<void()> next) {
        const TaskRecord *t = m_graph.find(taskId);
        if (!t || t->isTerminal()) {
            next();
            return;
        }
        util::runInWorker(this, [folder = m_opts.folder, base = t->baseRev, head = t->headCommit,
                                 ref = m_opts.refPrefix + QStringLiteral("/%1-merged").arg(taskId)]() {
            return workspace::mergeIntoFolder(folder, base, head, ref, QStringLiteral("zabot: result of a task"));
        }, [this, taskId, next](const workspace::FolderChange &c) {
            next();
            TaskRecord *rec = m_graph.find(taskId);
            if (!rec || rec->isTerminal() || m_finished)
                return;
            event(QStringLiteral("workspaces.merge_settled"), QStringLiteral("task:%1").arg(taskId),
                  QJsonObject{ { "operation_id", taskId }, { "status", c.ok ? "merged" : c.conflict ? "conflict" : "failed" } });
            if (!c.ok) {
                failTask(taskId, c.conflict
                                 ? QStringLiteral("O resultado mexe nas mesmas linhas que a pasta da sessão e não foi aplicado. Ele está em `%1`.\n%2")
                                           .arg(rec->branchRef, c.error)
                                 : QStringLiteral("Não foi possível trazer o resultado para a pasta: %1. Ele está em `%2`.").arg(c.error, rec->branchRef));
                return;
            }
            rec->mergedCommit = c.commit;
            completeTask(taskId, rec->summary);
        });
    });
}

void OrchestratorEngine::completeTask(const QString &taskId, const QString &summary)
{
    TaskRecord *t = m_graph.find(taskId);
    if (!t || t->isTerminal())
        return;
    t->status = QStringLiteral("completed");
    t->substatus = QStringLiteral("completed");
    t->summary = summary;
    t->updatedAtMs = nowMs();
    event(QStringLiteral("orchestration.task_finished"), QStringLiteral("task:%1").arg(taskId),
          QJsonObject{ { "task_id", taskId }, { "status", "completed" }, { "summary_ref", summary.left(200) } });
    say(QStringLiteral("  ✓ %1 concluída%2").arg(taskId, t->mergedCommit.isEmpty() ? QString() : QStringLiteral(" (merge ") + t->mergedCommit.left(10) + QLatin1Char(')')));
    m_hub.revokePrincipal(t->principalId);
    m_bus.unregisterRecipient(t->principalId);
    releaseTaskProfile(taskId);
    closeTask(taskId);
    notifyWaiters(taskId);
    emitPlan();
    persist();
    scheduleReadyTasks();
}

void OrchestratorEngine::failTask(const QString &taskId, const QString &error)
{
    TaskRecord *t = m_graph.find(taskId);
    if (!t || t->isTerminal())
        return;
    t->status = QStringLiteral("failed");
    t->substatus = QStringLiteral("failed");
    t->error = error.left(1000);
    t->updatedAtMs = nowMs();
    event(QStringLiteral("orchestration.task_finished"), QStringLiteral("task:%1").arg(taskId),
          QJsonObject{ { "task_id", taskId }, { "status", "failed" }, { "summary_ref", t->error.left(200) } });
    say(QStringLiteral("  ✗ %1 falhou: %2").arg(taskId, t->error.left(200)));
    m_hub.revokePrincipal(t->principalId);
    m_bus.unregisterRecipient(t->principalId);
    releaseTaskProfile(taskId);
    closeTask(taskId);
    notifyWaiters(taskId);
    emitPlan();
    persist();
    scheduleReadyTasks();
}

void OrchestratorEngine::runMetricCheck(std::function<void(bool, std::optional<double>, const QString &)> done)
{
    const int samples = m_cfg.rsi.enabled ? m_cfg.rsi.samples : 1;
    runMetricSamples(m_integrationDir, samples, QStringLiteral("turn-%1").arg(m_state.orchestratorTurns),
                     [done](bool ok, std::optional<double> val, const QList<double> &, const QString &err) {
        done(ok, val, err);
    });
}

void OrchestratorEngine::runMetricSamples(const QString &cwd, int samples, const QString &logTag,
                                          std::function<void(bool, std::optional<double>, const QList<double> &, const QString &)> done)
{
    if (m_cfg.rsi.enabled && m_cfg.rsi.serializeMetrics) {
        m_metricQueue.append(MetricJob{ cwd, qMax(1, samples), logTag, std::move(done) });
        drainMetricQueue();
        return;
    }
    runMetricSampleStep(cwd, qMax(1, samples), logTag, {}, std::move(done));
}

void OrchestratorEngine::drainMetricQueue()
{
    if (m_metricJobActive || m_metricQueue.isEmpty() || m_finished || m_stopRequested)
        return;
    MetricJob job = m_metricQueue.takeFirst();
    m_metricJobActive = true;
    runMetricSampleStep(job.cwd, job.samples, job.logTag, {},
                        [this, cb = std::move(job.done)](bool ok, std::optional<double> val, const QList<double> &raw, const QString &err) mutable {
        m_metricJobActive = false;
        if (cb)
            cb(ok, val, raw, err);
        drainMetricQueue();
    });
}

void OrchestratorEngine::runMetricSampleStep(const QString &cwd, int remaining, const QString &logTag, QList<double> acc,
                                             std::function<void(bool, std::optional<double>, const QList<double> &, const QString &)> done)
{
    QString program = QStringLiteral("/bin/sh");
    QStringList args{ QStringLiteral("-c"), m_cfg.metricCommand };
    QProcessEnvironment env = commandEnv();
    const goals::SandboxPolicy pol = buildSandbox({}, cwd, true);
    if (pol.enabled)
        goals::sandbox::wrap(pol, env, &program, &args);
    goals::ProcessTask::Options o;
    o.program = program;
    o.args = args;
    o.cwd = cwd;
    o.timeoutMs = m_cfg.metricTimeoutS * 1000;
    o.env = env;
    o.logPath = m_runDir + QStringLiteral("/logs/metric-%1.log").arg(logTag);
    const quint64 seed = QRandomGenerator::system()->generate64();
    o.stdinData = QByteArray::number(qulonglong(seed)) + '\n';
    goals::ProcessTask::start(this, o, [this, cwd, remaining, logTag, acc, done](const goals::ProcessResult &r) mutable {
        if (!r.ok()) {
            done(false, std::nullopt, acc, r.describe());
            return;
        }
        const QRegularExpression re(m_cfg.metricPattern, QRegularExpression::MultilineOption);
        auto it = re.globalMatch(QString::fromUtf8(r.output));
        std::optional<double> last;
        while (it.hasNext()) {
            const auto m = it.next();
            bool ok = false;
            const double v = m.captured(1).toDouble(&ok);
            if (ok && std::isfinite(v))
                last = v;
        }
        if (!last) {
            done(false, std::nullopt, acc, QStringLiteral("Padrão da métrica não encontrado na saída."));
            return;
        }
        acc.append(*last);
        if (remaining > 1) {
            runMetricSampleStep(cwd, remaining - 1, logTag, std::move(acc), std::move(done));
            return;
        }
        QList<double> sorted = acc;
        std::sort(sorted.begin(), sorted.end());
        double agg = sorted.first();
        switch (m_cfg.rsi.aggregate) {
        case goals::MetricSpec::Aggregate::Min:
            agg = sorted.first();
            break;
        case goals::MetricSpec::Aggregate::Max:
            agg = sorted.last();
            break;
        case goals::MetricSpec::Aggregate::Mean: {
            double sum = 0.0;
            for (double v : sorted) sum += v;
            agg = sum / double(sorted.size());
            break;
        }
        case goals::MetricSpec::Aggregate::Median: {
            const int n = sorted.size();
            agg = (n % 2 == 1) ? sorted.at(n / 2) : (0.5 * (sorted.at(n / 2 - 1) + sorted.at(n / 2)));
            break;
        }
        }
        done(true, agg, acc, QString());
    });
}

bool OrchestratorEngine::isBetterMetric(double candidate, std::optional<double> best) const
{
    if (!best)
        return true;
    const double delta = m_cfg.rsi.minDelta;
    if (m_cfg.metricDirection == goals::Direction::Minimize)
        return delta > 0.0 ? (candidate <= (*best - delta)) : (candidate < (*best - 1e-12));
    return delta > 0.0 ? (candidate >= (*best + delta)) : (candidate > (*best + 1e-12));
}

void OrchestratorEngine::recordRsiEvent(RsiRecord rec)
{
    if (rec.timestampMs <= 0)
        rec.timestampMs = nowMs();
    m_state.rsiHistory.append(rec);
    while (m_state.rsiHistory.size() > 50)
        m_state.rsiHistory.removeFirst();
    if (m_store)
        m_store->appendResultTsv(rec);
}

void OrchestratorEngine::drainRsiProposalQueue()
{
    if (m_rsiProposalBusy || m_rsiProposalQueue.isEmpty() || m_finished || m_stopRequested)
        return;
    const RsiProposal prop = m_rsiProposalQueue.takeFirst();
    TaskRecord *t = m_graph.find(prop.taskId);
    if (!t || t->isTerminal()) {
        drainRsiProposalQueue();
        return;
    }
    m_rsiProposalBusy = true;

    if (!isBetterMetric(prop.candidateMetric, m_state.bestMetric)) {
        t->metricOutcome = QStringLiteral("discarded");
        ++m_state.rsiDiscarded;
        RsiRecord rr;
        rr.wave = t->wave;
        rr.taskId = prop.taskId;
        rr.rev = prop.candidateRev;
        rr.profile = t->assignedProfile;
        rr.effort = m_taskEfforts.value(prop.taskId);
        rr.metric = prop.candidateMetric;
        rr.bestAfter = m_state.bestMetric;
        rr.outcome = QStringLiteral("discarded");
        rr.reason = QStringLiteral("não melhorou o melhor atual");
        rr.timestampMs = nowMs();
        recordRsiEvent(rr);
        event(QStringLiteral("orchestration.rsi_candidate_evaluated"),
              QStringLiteral("task:%1").arg(prop.taskId),
              QJsonObject{ { "task_id", prop.taskId }, { "wave", rr.wave }, { "outcome", "discarded" },
                           { "metric", prop.candidateMetric },
                           { "best_metric", m_state.bestMetric ? QJsonValue(*m_state.bestMetric) : QJsonValue() } });
        say(QStringLiteral("  ○ %1 descartada: métrica %2 (melhor atual: %3)")
                    .arg(prop.taskId)
                    .arg(prop.candidateMetric, 0, 'g', 10)
                    .arg(m_state.bestMetric ? QString::number(*m_state.bestMetric, 'g', 10) : QStringLiteral("—")));
        m_rsiProposalBusy = false;
        completeTask(prop.taskId, t->summary);
        drainRsiProposalQueue();
        return;
    }

    if (m_state.bestRev.isEmpty() || prop.baseRev == m_state.bestRev) {
        finalizeRsiAccept(prop, prop.candidateRev, prop.candidateMetric, QStringLiteral("direct"), false);
        return;
    }

    // Concurrent bestRev moved while this task ran in parallel: try pure-git 3-way merge onto bestRev!
    struct MergePrep { bool merged = false; QString commit; QString error; };
    const QString repo = m_state.repoRoot;
    const QString bestRev = m_state.bestRev;
    const QString candRev = prop.candidateRev;
    const QString baseRev = prop.baseRev;
    const QString title = t->title;
    const QString taskId = prop.taskId;
    util::runInWorker(this, [repo, bestRev, candRev, baseRev, title, taskId]() {
        MergePrep mp;
        const util::CommandResult mt = util::git(repo, { QStringLiteral("merge-tree"), QStringLiteral("--write-tree"),
                                                         QStringLiteral("--merge-base=") + baseRev, bestRev, candRev });
        if (!mt.ok()) {
            mp.error = mt.failure();
            return mp;
        }
        const QString tree = mt.text().section(QLatin1Char('\n'), 0, 0).trimmed();
        if (tree.isEmpty()) {
            mp.error = QStringLiteral("árvore vazia no merge-tree");
            return mp;
        }
        const util::CommandResult ct = util::git(repo, { QStringLiteral("commit-tree"), tree, QStringLiteral("-p"), bestRev,
                                                         QStringLiteral("-m"), QStringLiteral("zabot rsi-merge(%1): %2").arg(taskId, title) });
        if (!ct.ok()) {
            mp.error = ct.failure();
            return mp;
        }
        mp.merged = true;
        mp.commit = ct.text().trimmed();
        return mp;
    }, [this, prop](const MergePrep &mp) {
        TaskRecord *rec = m_graph.find(prop.taskId);
        if (m_finished || m_stopRequested || !rec || rec->isTerminal()) {
            m_rsiProposalBusy = false;
            drainRsiProposalQueue();
            return;
        }
        auto tryReplaceFallback = [this, prop]() {
            TaskRecord *rf = m_graph.find(prop.taskId);
            if (!rf || rf->isTerminal() || m_finished || m_stopRequested) {
                m_rsiProposalBusy = false;
                drainRsiProposalQueue();
                return;
            }
            if (!isBetterMetric(prop.candidateMetric, m_state.bestMetric)) {
                rf->metricOutcome = QStringLiteral("discarded");
                ++m_state.rsiDiscarded;
                RsiRecord rr;
                rr.wave = rf->wave;
                rr.taskId = prop.taskId;
                rr.rev = prop.candidateRev;
                rr.profile = rf->assignedProfile;
                rr.effort = m_taskEfforts.value(prop.taskId);
                rr.metric = prop.candidateMetric;
                rr.bestAfter = m_state.bestMetric;
                rr.outcome = QStringLiteral("discarded");
                rr.reason = QStringLiteral("superada por melhora paralela");
                rr.timestampMs = nowMs();
                recordRsiEvent(rr);
                say(QStringLiteral("  ○ %1 descartada: superada por melhora paralela (%2 vs %3)")
                            .arg(prop.taskId).arg(prop.candidateMetric, 0, 'g', 10)
                            .arg(m_state.bestMetric ? QString::number(*m_state.bestMetric, 'g', 10) : QStringLiteral("—")));
                m_rsiProposalBusy = false;
                completeTask(prop.taskId, rf->summary);
                drainRsiProposalQueue();
                return;
            }
            // Standalone candidate still beats bestRev: build a monotonic commit on top of bestRev with candidate's tree.
            util::runInWorker(this, [repo = m_state.repoRoot, bestRev = m_state.bestRev, candRev = prop.candidateRev,
                                     wt = rf->worktreePath, tid = prop.taskId, title = rf->title]() {
                const util::CommandResult tr = util::git(repo, { QStringLiteral("rev-parse"), candRev + QStringLiteral("^{tree}") });
                if (!tr.ok())
                    return QString();
                const QString tree = tr.text().trimmed();
                const util::CommandResult ct = util::git(repo, { QStringLiteral("commit-tree"), tree, QStringLiteral("-p"), bestRev,
                                                                 QStringLiteral("-m"), QStringLiteral("zabot rsi-replace(%1): %2").arg(tid, title) });
                if (!ct.ok())
                    return QString();
                const QString commit = ct.text().trimmed();
                util::git(wt, { QStringLiteral("reset"), QStringLiteral("--hard"), commit });
                return commit;
            }, [this, prop](const QString &replacedCommit) {
                if (replacedCommit.isEmpty()) {
                    m_rsiProposalBusy = false;
                    failTask(prop.taskId, QStringLiteral("Falha ao criar commit substituto RSI."));
                    drainRsiProposalQueue();
                    return;
                }
                finalizeRsiAccept(prop, replacedCommit, prop.candidateMetric, QStringLiteral("replaced"), false);
            });
        };

        if (!mp.merged || mp.commit.isEmpty()) {
            tryReplaceFallback();
            return;
        }
        const QString wt = rec->worktreePath;
        goals::git::sequence(this, wt,
                             { { QStringLiteral("reset"), QStringLiteral("--hard"), mp.commit },
                               { QStringLiteral("clean"), QStringLiteral("-fd") } },
                             [this, prop, mp, wt, tryReplaceFallback](bool rok, const QString &) {
            if (!rok || m_finished || m_stopRequested) {
                tryReplaceFallback();
                return;
            }
            auto measureRebased = [this, prop, mp, wt, tryReplaceFallback]() {
                runMetricSamples(wt, m_cfg.rsi.samples, QStringLiteral("rebased-") + prop.taskId,
                                 [this, prop, mp, tryReplaceFallback](bool mok, std::optional<double> mval, const QList<double> &, const QString &) {
                    if (mok && mval && isBetterMetric(*mval, m_state.bestMetric)) {
                        finalizeRsiAccept(prop, mp.commit, *mval, QStringLiteral("rebased"), false);
                        return;
                    }
                    tryReplaceFallback();
                });
            };
            const TaskRecord *cur = m_graph.find(prop.taskId);
            if (cur && cur->verify && !m_cfg.verifyCommand.isEmpty()) {
                runVerify(prop.taskId, wt, [measureRebased, tryReplaceFallback](bool vok, const QString &) {
                    if (vok) measureRebased();
                    else tryReplaceFallback();
                });
            } else {
                measureRebased();
            }
        });
    });
}

void OrchestratorEngine::finalizeRsiAccept(const RsiProposal &prop, const QString &finalRev,
                                           double finalMetric, const QString &via, bool confirmed)
{
    TaskRecord *t = m_graph.find(prop.taskId);
    if (m_finished || m_stopRequested || !t || t->isTerminal()) {
        m_rsiProposalBusy = false;
        drainRsiProposalQueue();
        return;
    }
    if (!confirmed && m_cfg.rsi.confirmSamples > 0 && hitsMetricTarget(finalMetric)) {
        runMetricSamples(t->worktreePath, m_cfg.rsi.confirmSamples, QStringLiteral("confirm-") + prop.taskId,
                         [this, prop, finalRev, finalMetric, via](bool cok, std::optional<double> cval, const QList<double> &, const QString &cerr) {
            TaskRecord *rc = m_graph.find(prop.taskId);
            if (m_finished || m_stopRequested || !rc || rc->isTerminal()) {
                m_rsiProposalBusy = false;
                drainRsiProposalQueue();
                return;
            }
            const bool ok = cok && cval && isBetterMetric(*cval, m_state.bestMetric) && hitsMetricTarget(*cval);
            event(QStringLiteral("orchestration.rsi_goal_confirmation"),
                  QStringLiteral("task:%1").arg(prop.taskId),
                  QJsonObject{ { "task_id", prop.taskId }, { "commit", finalRev },
                               { "metric", finalMetric },
                               { "confirm_metric", cval ? QJsonValue(*cval) : QJsonValue() },
                               { "confirmed", ok } });
            if (!ok) {
                rc->metricOutcome = QStringLiteral("unconfirmed");
                ++m_state.rsiDiscarded;
                RsiRecord rr;
                rr.wave = rc->wave;
                rr.taskId = prop.taskId;
                rr.rev = finalRev;
                rr.profile = rc->assignedProfile;
                rr.effort = m_taskEfforts.value(prop.taskId);
                rr.metric = cval ? cval : std::optional<double>(finalMetric);
                rr.bestAfter = m_state.bestMetric;
                rr.outcome = QStringLiteral("unconfirmed");
                rr.via = via;
                rr.reason = cerr.isEmpty() ? QStringLiteral("não confirmou o alvo") : cerr;
                rr.timestampMs = nowMs();
                recordRsiEvent(rr);
                say(QStringLiteral("  ○ %1 descartada: não confirmou o alvo em amostras extras.").arg(prop.taskId));
                m_rsiProposalBusy = false;
                completeTask(prop.taskId, rc->summary);
                drainRsiProposalQueue();
                return;
            }
            finalizeRsiAccept(prop, finalRev, *cval, via, true);
        });
        return;
    }

    const std::optional<double> prevMetric = m_state.bestMetric;
    const QString prevBest = m_state.bestRev;
    m_state.pendingRef = {{"task_id", prop.taskId}, {"metric", finalMetric}, {"commit", finalRev},
                          {"previous_commit", prevBest}, {"outcome", "kept"}, {"via", via}};
    persist();
    if (m_storageFailed)
        return;
    QStringList updateArgs{ QStringLiteral("update-ref"), m_state.targetRef, finalRev };
    if (!prevBest.isEmpty())
        updateArgs << prevBest;
    goals::git::run(this, m_state.repoRoot, updateArgs,
                    [this, prop, finalRev, finalMetric, via, prevMetric](const goals::ProcessResult &ru) {
        if (!ru.ok()) {
            m_state.pendingRef = {};
            finishRun("failed", QStringLiteral("Conflito ao avançar a referência RSI."), ExitSetupFailed);
            return;
        }
        TaskRecord *rt = m_graph.find(prop.taskId);
        if (m_finished || m_stopRequested || !rt) {
            m_rsiProposalBusy = false;
            drainRsiProposalQueue();
            return;
        }
        m_state.pendingRef = {};
        m_state.targetRev = finalRev;
        m_state.bestRev = finalRev;
        m_state.bestMetric = finalMetric;
        rt->mergedCommit = finalRev;
        rt->headCommit = finalRev;
        rt->metric = finalMetric;
        rt->metricOutcome = QStringLiteral("kept");
        ++m_state.rsiKept;
        m_waveImproved = true;

        RsiRecord rr;
        rr.wave = rt->wave;
        rr.taskId = prop.taskId;
        rr.rev = finalRev;
        rr.profile = rt->assignedProfile;
        rr.effort = m_taskEfforts.value(prop.taskId);
        rr.metric = finalMetric;
        rr.bestAfter = finalMetric;
        rr.outcome = QStringLiteral("kept");
        rr.via = via;
        rr.timestampMs = nowMs();
        recordRsiEvent(rr);
        event(QStringLiteral("orchestration.rsi_candidate_evaluated"),
              QStringLiteral("task:%1").arg(prop.taskId),
              QJsonObject{ { "task_id", prop.taskId }, { "wave", rr.wave }, { "outcome", "kept" },
                           { "via", via }, { "metric", finalMetric },
                           { "previous_metric", prevMetric ? QJsonValue(*prevMetric) : QJsonValue() },
                           { "commit", finalRev } });
        say(QStringLiteral("  ★ %1 aceita (%2): métrica %3 → %4 (alvo: %5)")
                    .arg(prop.taskId, via,
                         prevMetric ? QString::number(*prevMetric, 'g', 10) : QStringLiteral("—"),
                         QString::number(finalMetric, 'g', 10),
                         m_cfg.metricTarget ? QString::number(*m_cfg.metricTarget, 'g', 10) : QStringLiteral("—")));
        persist();

        updateIntegrationCheckout(finalRev, [this, prop, finalRev, finalMetric](bool ok, const QString &err) {
            if (!ok) {
                finishRun("failed", err, ExitFailed);
                return;
            }
            const TaskRecord *cur = m_graph.find(prop.taskId);
            const QString sum = cur ? cur->summary : QString();
            const bool goalHit = m_cfg.rsi.stopOnGoal && hitsMetricTarget(finalMetric);
            if (goalHit) {
                const int hitWave = (cur && cur->wave > 0) ? cur->wave : (m_state.rsiWave + 1);
                m_state.rsiWave = qMax(m_state.rsiWave, hitWave);
                m_rsiProposalQueue.clear();
                m_rsiProposalBusy = false;
                m_stopRequested = true;
                m_stopStatus = QStringLiteral("goal_met");
                completeTask(prop.taskId, sum);
                for (const TaskRecord &other : m_graph.allTasks()) {
                    if (!other.isTerminal())
                        toolTaskCancel({ { "task_id", other.taskId }, { "reason", "Meta RSI atingida." } }, [](bool, const QString &, const QJsonObject &) {});
                }
                event(QStringLiteral("orchestration.rsi_goal_met"),
                      QStringLiteral("run:%1").arg(m_state.runId),
                      QJsonObject{ { "wave", m_state.rsiWave }, { "task_id", prop.taskId },
                                   { "commit", finalRev }, { "metric", finalMetric } });
                finishRun(QStringLiteral("goal_met"),
                          QStringLiteral("Meta atingida (%1 vs alvo %2).")
                                  .arg(finalMetric, 0, 'g', 10).arg(*m_cfg.metricTarget, 0, 'g', 10),
                          ExitCompleted);
                return;
            }
            m_rsiProposalBusy = false;
            completeTask(prop.taskId, sum);
            drainRsiProposalQueue();
        });
    });
}

bool OrchestratorEngine::hitsMetricTarget(double value) const
{
    if (!m_cfg.metricTarget)
        return false;
    return m_cfg.metricDirection == goals::Direction::Minimize ? (value <= *m_cfg.metricTarget) : (value >= *m_cfg.metricTarget);
}

// ---------------------------------------------------------------------------------------------
// Hub tools

void OrchestratorEngine::handleHubTool(const hub::Principal &p, const QString &name,
                                       const QJsonObject &args, hub::ToolReply reply)
{
    if (name == QLatin1String("task_create")) { toolTaskCreate(p, args, std::move(reply)); return; }
    if (name == QLatin1String("task_status")) { toolTaskStatus(args, std::move(reply)); return; }
    if (name == QLatin1String("task_wait")) { toolTaskWait(args, std::move(reply)); return; }
    if (name == QLatin1String("task_result")) { toolTaskResult(args, std::move(reply)); return; }
    if (name == QLatin1String("task_cancel")) { toolTaskCancel(args, std::move(reply)); return; }
    if (name == QLatin1String("handoff")) { toolHandoff(p, args, std::move(reply)); return; }
    if (name == QLatin1String("board_read")) { toolBoardRead(args, std::move(reply)); return; }
    if (name == QLatin1String("board_write")) { toolBoardWrite(p, args, std::move(reply)); return; }
    if (name == QLatin1String("artifact_put")) { toolArtifactPut(p, args, std::move(reply)); return; }
    if (name == QLatin1String("artifact_get")) { toolArtifactGet(args, std::move(reply)); return; }
    if (name == QLatin1String("agents_available")) { toolAgentsAvailable(args, std::move(reply)); return; }
    if (name == QLatin1String("message_agent")) { toolMessageAgent(p, args, std::move(reply)); return; }
    if (name == QLatin1String("goal_status")) { toolGoalStatus(args, std::move(reply)); return; }
    if (name == QLatin1String("goal_stop")) { toolGoalStop(args, std::move(reply)); return; }
    if (m_toolExtension && m_toolExtension(p, name, args, reply))
        return;
    reply(false, QStringLiteral("Ferramenta desconhecida: %1").arg(name), {});
}

void OrchestratorEngine::toolTaskCreate(const hub::Principal &p, const QJsonObject &args, hub::ToolReply reply)
{
    if (p.depth >= m_cfg.maxDepth) {
        reply(false, QStringLiteral("Profundidade máxima (%1) atingida.").arg(m_cfg.maxDepth), {});
        return;
    }
    TaskRecord t;
    t.runId = m_state.runId;
    t.parentTaskId = p.taskId;
    t.depth = p.taskId.isEmpty() ? 0 : (p.depth + 1);
    t.title = args.value("title").toString().trimmed();
    t.prompt = args.value("prompt").toString().trimmed();
    t.role = args.value("role").toString(QStringLiteral("implement"));
    t.requestedAgent = args.value("agent").toString().trimmed();
    t.requestedModel = args.value("model").toString().trimmed();
    t.workspaceMode = args.value("workspace").toString(QStringLiteral("new"));
    t.verify = args.value("verify").toBool(true);
    t.priority = args.value("priority").toInt(0);
    t.budget = TaskBudget::fromJson(args.value("budget").toObject());
    t.idempotencyKey = args.value("idempotency_key").toString().trimmed();
    t.wave = m_state.rsiWave + 1;
    for (const QJsonValue &dv : args.value("depends_on").toArray())
        t.dependsOn << dv.toString();

    const auto res = m_graph.addTask(t, m_cfg.maxTasks);
    if (!res.ok) {
        reply(false, res.error, {});
        return;
    }
    if (!res.deduplicated) {
        ++m_waveTaskCount;
        event(QStringLiteral("orchestration.task_created"), QStringLiteral("task:%1").arg(res.taskId),
              QJsonObject{ { "task_id", res.taskId }, { "run_id", m_state.runId },
                           { "parent_task_id", p.taskId }, { "title", t.title }, { "role", t.role },
                           { "depends_on", QJsonArray::fromStringList(t.dependsOn) } });
        emitPlan();
        persist();
        scheduleReadyTasks();
    }
    const TaskRecord *cur = m_graph.find(res.taskId);
    const QJsonObject out{
        { "task_id", res.taskId },
        { "status", cur ? cur->status : QStringLiteral("queued") },
        { "agent", cur ? cur->assignedAgent : QString() },
        { "account", cur ? cur->assignedAccount : QString() },
        { "warm", cur ? cur->warmStart : false },
        { "deduplicated", res.deduplicated }
    };
    reply(true, res.deduplicated
                  ? QStringLiteral("Tarefa já existente (idempotency_key): %1").arg(res.taskId)
                  : QStringLiteral("Tarefa criada: %1 (%2)").arg(res.taskId, t.title),
          out);
}

void OrchestratorEngine::toolTaskStatus(const QJsonObject &args, hub::ToolReply reply)
{
    QJsonArray arr;
    QStringList lines;
    for (const QJsonValue &tv : args.value("task_ids").toArray()) {
        const QString id = tv.toString();
        const TaskRecord *t = m_graph.find(id);
        if (!t) {
            arr.append(QJsonObject{ { "task_id", id }, { "status", "not_found" } });
            lines << QStringLiteral("%1: não encontrada").arg(id);
            continue;
        }
        QJsonObject tj{ { "task_id", t->taskId }, { "status", t->status },
                        { "substatus", t->substatus }, { "agent", t->assignedAgent } };
        if (t->wave > 0) tj.insert("wave", t->wave);
        if (t->metric) tj.insert("metric", *t->metric);
        if (!t->metricOutcome.isEmpty()) tj.insert("metric_outcome", t->metricOutcome);
        arr.append(tj);
        lines << QStringLiteral("%1: %2 (%3%4%5)")
                .arg(t->taskId, t->status, t->assignedProfile,
                     t->metric ? QStringLiteral(", métrica=") + QString::number(*t->metric, 'g', 10) : QString(),
                     t->metricOutcome.isEmpty() ? QString() : QStringLiteral(", ") + t->metricOutcome);
    }
    reply(true, lines.join(QLatin1Char('\n')), QJsonObject{ { "tasks", arr } });
}

void OrchestratorEngine::toolTaskWait(const QJsonObject &args, hub::ToolReply reply)
{
    QStringList ids;
    for (const QJsonValue &v : args.value("task_ids").toArray())
        ids << v.toString();
    if (ids.isEmpty()) {
        reply(false, QStringLiteral("Informe task_ids."), {});
        return;
    }
    const bool waitAll = args.value("until").toString(QStringLiteral("any")) == QLatin1String("all");
    const int timeoutS = qBound(1, args.value("timeout_s").toInt(60), 300);

    Waiter w;
    w.id = m_nextWaiterId++;
    w.taskIds = ids;
    w.waitAll = waitAll;
    w.reply = std::move(reply);
    bool alreadyDone = waitAll;
    for (const QString &id : ids) {
        const TaskRecord *t = m_graph.find(id);
        const QString st = t ? t->status : QStringLiteral("not_found");
        w.initialStatuses.insert(id, st);
        const bool term = !t || t->isTerminal();
        if (!waitAll && term)
            alreadyDone = true;
        if (waitAll && !term)
            alreadyDone = false;
    }
    if (alreadyDone) {
        m_waiters.append(w);
        resolveWaiter(m_waiters.size() - 1, false);
        return;
    }
    w.timer = new QTimer(this);
    w.timer->setSingleShot(true);
    const quint64 wid = w.id;
    connect(w.timer, &QTimer::timeout, this, [this, wid]() {
        for (int i = 0; i < m_waiters.size(); ++i) {
            if (m_waiters[i].id == wid) {
                resolveWaiter(i, true);
                return;
            }
        }
    });
    m_waiters.append(w);
    m_waiters.last().timer->start(timeoutS * 1000);
}

void OrchestratorEngine::notifyWaiters(const QString &changedTaskId)
{
    for (int i = m_waiters.size() - 1; i >= 0; --i) {
        const Waiter &w = m_waiters.at(i);
        if (!w.taskIds.contains(changedTaskId))
            continue;
        bool satisfied = false;
        if (w.waitAll) {
            satisfied = true;
            for (const QString &id : w.taskIds) {
                const TaskRecord *t = m_graph.find(id);
                if (t && !t->isTerminal()) {
                    satisfied = false;
                    break;
                }
            }
        } else {
            const TaskRecord *t = m_graph.find(changedTaskId);
            if (!t || t->status != w.initialStatuses.value(changedTaskId) || t->isTerminal())
                satisfied = true;
        }
        if (satisfied)
            resolveWaiter(i, false);
    }
}

void OrchestratorEngine::resolveWaiter(int index, bool timedOut)
{
    if (index < 0 || index >= m_waiters.size())
        return;
    Waiter w = m_waiters.takeAt(index);
    if (w.timer) {
        w.timer->stop();
        w.timer->deleteLater();
    }
    QJsonArray changed;
    QJsonArray tasks;
    QStringList lines;
    for (const QString &id : w.taskIds) {
        const TaskRecord *t = m_graph.find(id);
        const QString st = t ? t->status : QStringLiteral("not_found");
        if (st != w.initialStatuses.value(id) || (t && t->isTerminal()))
            changed.append(id);
        tasks.append(QJsonObject{ { "task_id", id }, { "status", st } });
        lines << QStringLiteral("%1: %2").arg(id, st);
    }
    w.reply(true, QStringLiteral("%1%2").arg(timedOut ? QStringLiteral("Timeout parcial:\n") : QString(), lines.join(QLatin1Char('\n'))),
            QJsonObject{ { "changed", changed }, { "tasks", tasks }, { "timed_out", timedOut } });
}

void OrchestratorEngine::toolTaskResult(const QJsonObject &args, hub::ToolReply reply)
{
    const QString id = args.value("task_id").toString();
    const TaskRecord *t = m_graph.find(id);
    if (!t) {
        reply(false, QStringLiteral("Tarefa não encontrada: %1").arg(id), {});
        return;
    }
    auto sendReply = [t, reply](const QString &diffText) {
        QJsonObject out{
            { "task_id", t->taskId },
            { "status", t->status },
            { "summary", t->summary },
            { "branch", t->branchRef },
            { "diffstat", t->diffStat },
            { "verify", t->verified },
            { "artifacts", QJsonArray::fromStringList(t->artifacts) }
        };
        if (!t->mergedCommit.isEmpty())
            out.insert("merged_commit", t->mergedCommit);
        if (t->wave > 0)
            out.insert("wave", t->wave);
        if (t->metric)
            out.insert("metric", *t->metric);
        if (!t->metricOutcome.isEmpty())
            out.insert("metric_outcome", t->metricOutcome);
        if (!t->error.isEmpty())
            out.insert("error", t->error);
        if (!diffText.isEmpty())
            out.insert("diff", diffText);
        QString txt = QStringLiteral("Tarefa %1 [%2]\nResumo: %3")
                .arg(t->taskId, t->status, !t->error.isEmpty() ? t->error : t->summary);
        if (t->metric || !t->metricOutcome.isEmpty()) {
            txt += QStringLiteral("\nMétrica: %1 (%2)")
                    .arg(t->metric ? QString::number(*t->metric, 'g', 10) : QStringLiteral("—"),
                         t->metricOutcome.isEmpty() ? QStringLiteral("—") : t->metricOutcome);
        }
        if (!t->diffStat.isEmpty())
            txt += QStringLiteral("\nDiffstat:\n%1").arg(t->diffStat);
        if (!diffText.isEmpty())
            txt += QStringLiteral("\nDiff:\n%1").arg(diffText);
        reply(true, txt, out);
    };
    if (args.value("include_diff").toBool(false) && !t->baseRev.isEmpty() && !t->headCommit.isEmpty()) {
        workspace::WorktreeManager::diffText(this, m_state.repoRoot, t->baseRev, t->headCommit, 16384,
                                             [sendReply](bool, const QString &diff) { sendReply(diff); });
    } else {
        sendReply(QString());
    }
}

void OrchestratorEngine::toolTaskCancel(const QJsonObject &args, hub::ToolReply reply)
{
    const QString id = args.value("task_id").toString();
    const QString reason = args.value("reason").toString(QStringLiteral("Cancelado pelo orquestrador."));
    const bool cascade = args.value("cascade").toBool(true);
    const QStringList cancelled = m_graph.cancelTask(id, reason, cascade);
    for (const QString &cid : cancelled) {
        if (const TaskRecord *t = m_graph.find(cid))
            m_hub.revokePrincipal(t->principalId), m_bus.unregisterRecipient(t->principalId);
        releaseTaskProfile(cid);
        closeTask(cid);
        notifyWaiters(cid);
    }
    emitPlan();
    persist();
    reply(true, QStringLiteral("Canceladas: %1").arg(cancelled.isEmpty() ? QStringLiteral("nenhuma") : cancelled.join(QStringLiteral(", "))),
          QJsonObject{ { "cancelled", QJsonArray::fromStringList(cancelled) } });
}

void OrchestratorEngine::toolHandoff(const hub::Principal &p, const QJsonObject &args, hub::ToolReply reply)
{
    QString to = args.value("to").toString().trimmed();
    if (to.startsWith(QLatin1String("role:"))) {
        const QString wantRole = to.mid(5);
        for (const TaskRecord &t : m_graph.allTasks()) {
            if (t.role == wantRole && t.isActive() && !t.principalId.isEmpty()) {
                to = t.principalId;
                break;
            }
        }
    }
    const QString summary = args.value("summary").toString().trimmed();
    if (to.isEmpty() || summary.isEmpty()) {
        reply(false, QStringLiteral("Informe destino e resumo do handoff."), {});
        return;
    }
    const QString nextStep = args.value("next_step").toString().trimmed();
    QList<bus::Ref> refs;
    for (const QJsonValue &rv : args.value("refs").toArray())
        refs.append(bus::Ref::fromJson(rv.toObject()));
    const QString body = bus::HandoffComposer::compose(p.principalId, to, m_cfg.name, p.taskId, summary, nextStep, refs, {});
    bus::Envelope env;
    env.runId = m_state.runId;
    env.from = p.principalId;
    env.to = to;
    env.kind = QStringLiteral("handoff");
    env.body = body;
    env.refs = refs;
    const bus::DeliveryReceipt r = m_bus.send(env);
    event(QStringLiteral("agents.handoff"), QStringLiteral("run:%1").arg(m_state.runId),
          QJsonObject{ { "handoff_id", r.id }, { "from_principal", p.principalId }, { "to_principal", to }, { "warm", r.warm } });
    reply(true, QStringLiteral("Handoff enviado para %1 (%2).").arg(to, r.delivered ? QStringLiteral("entregue") : QStringLiteral("na fila")),
          QJsonObject{ { "handoff_id", r.id }, { "delivered", r.delivered }, { "warm", r.warm },
                       { "queued_position", r.queuedPosition } });
}

void OrchestratorEngine::toolBoardRead(const QJsonObject &args, hub::ToolReply reply)
{
    QStringList keys;
    for (const QJsonValue &v : args.value("keys").toArray())
        keys << v.toString();
    const QString prefix = args.value("prefix").toString();
    const QList<BoardEntry> entries = m_store->readBoard(m_state, keys, prefix);
    QJsonArray arr;
    QStringList lines;
    for (const BoardEntry &e : entries) {
        arr.append(e.toJson());
        lines << QStringLiteral("[%1 v%2 por %3]: %4").arg(e.key).arg(e.version).arg(e.author, e.text);
    }
    reply(true, lines.isEmpty() ? QStringLiteral("Quadro vazio.") : lines.join(QLatin1Char('\n')),
          QJsonObject{ { "entries", arr } });
}

void OrchestratorEngine::toolBoardWrite(const hub::Principal &p, const QJsonObject &args, hub::ToolReply reply)
{
    const QString key = args.value("key").toString();
    const QString text = args.value("text").toString();
    std::optional<int> expected;
    if (args.contains("expected_version") && args.value("expected_version").isDouble())
        expected = args.value("expected_version").toInt();
    int newVer = 0;
    QString err;
    if (!m_store->writeBoard(m_state, key, text, p.principalId, expected, &newVer, &err)) {
        reply(false, err, {});
        return;
    }
    persist();
    reply(true, QStringLiteral("Quadro atualizado: %1 (v%2).").arg(key).arg(newVer),
          QJsonObject{ { "key", key }, { "version", newVer } });
}

void OrchestratorEngine::toolArtifactPut(const hub::Principal &p, const QJsonObject &args, hub::ToolReply reply)
{
    const QString desc = args.value("description").toString();
    QByteArray data;
    if (args.contains("text")) {
        data = args.value("text").toString().toUtf8();
    } else if (args.contains("path")) {
        const TaskRecord *t = p.taskId.isEmpty() ? nullptr : m_graph.find(p.taskId);
        const QString base = t && !t->worktreePath.isEmpty() ? t->worktreePath : m_integrationDir;
        const QString rel = args.value("path").toString();
        const QString full = QFileInfo(base + QLatin1Char('/') + rel).canonicalFilePath();
        const QString canonBase = QFileInfo(base).canonicalFilePath();
        if (full.isEmpty() || !full.startsWith(canonBase + QLatin1Char('/'))) {
            reply(false, QStringLiteral("Caminho fora do worktree da tarefa."), {});
            return;
        }
        QFile f(full);
        if (!f.open(QIODevice::ReadOnly)) {
            reply(false, QStringLiteral("Não foi possível ler o arquivo."), {});
            return;
        }
        data = f.read(1024 * 1024);
    } else {
        reply(false, QStringLiteral("Informe path ou text."), {});
        return;
    }
    qint64 bytes = data.size();
    for (const auto &a : std::as_const(m_state.artifacts))
        bytes += a.sizeBytes;
    if (data.size() > 1024 * 1024 || bytes > 256 * 1024 * 1024 || m_state.artifacts.size() >= 4096) {
        reply(false, QStringLiteral("Limite de artefatos atingido."), {});
        return;
    }
    const ArtifactRecord rec = m_store->putArtifact(m_state, data, desc, p.principalId);
    if (TaskRecord *t = p.taskId.isEmpty() ? nullptr : m_graph.find(p.taskId))
        t->artifacts << rec.artifactId;
    persist();
    reply(true, QStringLiteral("Artefato salvo: %1 (%2 bytes).").arg(rec.artifactId).arg(rec.sizeBytes),
          QJsonObject{ { "artifact_id", rec.artifactId }, { "sha256", rec.sha256 }, { "size_bytes", double(rec.sizeBytes) } });
}

void OrchestratorEngine::toolArtifactGet(const QJsonObject &args, hub::ToolReply reply)
{
    ArtifactRecord meta;
    QByteArray data;
    bool truncated = false;
    const int maxBytes = args.value("max_bytes").toInt(65536);
    if (!m_store->getArtifact(m_state, args.value("artifact_id").toString(), args.value("sha256").toString(),
                              maxBytes, &meta, &data, &truncated)) {
        reply(false, QStringLiteral("Artefato não encontrado."), {});
        return;
    }
    const QString text = QString::fromUtf8(data);
    reply(true, text, QJsonObject{ { "artifact_id", meta.artifactId }, { "sha256", meta.sha256 },
                                   { "text", text }, { "truncated", truncated },
                                   { "size_bytes", double(meta.sizeBytes) } });
}

void OrchestratorEngine::toolAgentsAvailable(const QJsonObject &args, hub::ToolReply reply)
{
    const QString role = args.value("role").toString();
    QSet<QString> exclude;
    for (const QJsonValue &v : args.value("exclude_providers").toArray())
        exclude.insert(v.toString());
    const QList<router::CandidateInfo> cands = m_router.candidates(role, exclude);
    QJsonArray arr;
    QStringList lines;
    for (const router::CandidateInfo &c : cands) {
        arr.append(c.toJson());
        lines << QStringLiteral("- %1 (%2%3) · %4 · cota %5% · TTFT %6 ms")
                .arg(c.profileId, c.agent, c.model.isEmpty() ? QString() : QStringLiteral(" ") + c.model,
                     c.warm ? QStringLiteral("quente") : QStringLiteral("frio"))
                .arg(int(c.quotaHeadroom * 100)).arg(int(c.ttftMsAvg));
    }
    reply(true, lines.isEmpty() ? QStringLiteral("Nenhum agente disponível.") : lines.join(QLatin1Char('\n')),
          QJsonObject{ { "candidates", arr } });
}

void OrchestratorEngine::toolMessageAgent(const hub::Principal &p, const QJsonObject &args, hub::ToolReply reply)
{
    bus::Envelope env;
    env.runId = m_state.runId;
    env.from = p.principalId;
    env.to = args.value("agent").toString().trimmed();
    if (env.to.startsWith(QLatin1String("role:"))) {
        const QString wantRole = env.to.mid(5);
        for (const TaskRecord &t : m_graph.allTasks()) {
            if (t.role == wantRole && t.isActive() && !t.principalId.isEmpty()) {
                env.to = t.principalId;
                break;
            }
        }
    }
    env.kind = args.value("kind").toString(QStringLiteral("ask"));
    env.body = args.value("message").toString();
    if (env.to.isEmpty() || env.body.trimmed().isEmpty()) {
        reply(false, QStringLiteral("Informe agente e mensagem."), {});
        return;
    }
    env.priority = args.value("priority").toInt(0);
    for (const QJsonValue &rv : args.value("refs").toArray())
        env.refs.append(bus::Ref::fromJson(rv.toObject()));
    const bus::DeliveryReceipt r = m_bus.send(env);
    reply(true, QStringLiteral("Mensagem %1 para %2.").arg(r.delivered ? QStringLiteral("entregue") : QStringLiteral("enfileirada"), env.to),
          QJsonObject{ { "delivered", r.delivered }, { "warm", r.warm }, { "queued_position", r.queuedPosition } });
}

void OrchestratorEngine::toolGoalStatus(const QJsonObject &args, hub::ToolReply reply)
{
    const QString runId = args.value("run_id").toString().trimmed();
    const QJsonObject res = goals::control::goalStatusJson(runId);
    reply(res.value("ok").toBool(true), res.value("summary").toString(), res);
}

void OrchestratorEngine::toolGoalStop(const QJsonObject &args, hub::ToolReply reply)
{
    const QString runId = args.value("run_id").toString().trimmed();
    const QString reason = args.value("reason").toString(QStringLiteral("pedido via hub (goal_stop)"));
    const QJsonObject res = goals::control::requestGoalStop(runId, reason);
    reply(res.value("ok").toBool(false), res.value("message").toString(), res);
}

void OrchestratorEngine::emitPlan()
{
    QVariantList entries;
    for (const TaskRecord &t : m_graph.allTasks()) {
        QString status = QStringLiteral("pending");
        if (t.status == QLatin1String("working"))
            status = QStringLiteral("in_progress");
        else if (t.status == QLatin1String("completed"))
            status = QStringLiteral("completed");
        entries << QVariantMap{
            { QStringLiteral("content"), QStringLiteral("[%1] %2 (%3)").arg(t.taskId, t.title, t.assignedProfile.isEmpty() ? t.role : t.assignedProfile) },
            { QStringLiteral("priority"), t.priority > 0 ? QStringLiteral("high") : QStringLiteral("medium") },
            { QStringLiteral("status"), status }
        };
    }
    emit planChanged(entries);
}

void OrchestratorEngine::persist()
{
    m_state.updatedAtMs = nowMs();
    m_state.graph = m_graph.toJson();
    m_state.health = m_router.healthSnapshot();
    if (m_store && !m_storageFailed && !m_store->saveState(m_state)) {
        m_storageFailed = true;
        say(QStringLiteral("Falha ao gravar o checkpoint. Execução interrompida."));
        QTimer::singleShot(0, this, [this]() { requestStop(QStringLiteral("falha de persistência")); });
    }
}

void OrchestratorEngine::event(const QString &type, const QString &stream, const QJsonObject &payload)
{
    const auto safe = runs::redactFields(payload);
    if (m_store)
        m_store->appendEvent(type, stream, safe);
    if (m_eventSink)
        m_eventSink(type, stream, safe);
}

void OrchestratorEngine::say(const QString &line)
{
    emit log(runs::redact(line));
}

void OrchestratorEngine::onControlChanged()
{
    const QString stopFile = m_runDir + QStringLiteral("/control/stop");
    if (!QFileInfo::exists(stopFile))
        return;
    QString reason = QStringLiteral("pedido de parada recebido");
    QFile f(stopFile);
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        if (!o.value("reason").toString().isEmpty())
            reason = o.value("reason").toString();
    }
    QFile::remove(stopFile);
    requestStop(reason);
}

void OrchestratorEngine::requestStop(const QString &reason, const QString &status)
{
    if (m_finished || m_stopRequested)
        return;
    m_stopRequested = true;
    m_stopStatus = status;
    m_stopReason = reason;
    say(QStringLiteral("Parando run %1: %2").arg(m_state.runId, reason));
    beginShutdown(status, reason);
}

void OrchestratorEngine::beginShutdown(const QString &status, const QString &reason)
{
    for (int i = m_waiters.size() - 1; i >= 0; --i)
        resolveWaiter(i, true);
    if (!m_opts.sharedPool)
        m_pool.shutdownAll();
    finishRun(status, reason, status == QLatin1String("limit_reached") ? ExitLimit : ExitStopped);
}

void OrchestratorEngine::finishRun(const QString &status, const QString &reason, int exitCode)
{
    if (m_finished)
        return;
    m_finished = true;
    m_deadlineTimer.stop();
    m_heartbeat.stop();
    m_waveWatchdog.stop();
    m_cooldownTimer.stop();
    m_wavePauseTimer.stop();
    m_rsiProposalQueue.clear();
    m_rsiProposalBusy = false;
    m_metricQueue.clear();
    m_metricJobActive = false;
    const QHash<QString, QString> prevTaskPoolKeys = std::exchange(m_taskPoolKeys, {});
    for (const QString &tid : m_reservedProfiles.keys())
        releaseTaskProfile(tid);
    if (m_cfg.rsi.enabled && !m_opts.conversation && m_waveStartedMs > 0) {
        event("orchestration.rsi_wave_finished", "run:" + m_state.runId,
              {{"wave", status == "goal_met" ? m_state.rsiWave : m_state.rsiWave + 1},
               {"wall_ms", nowMs() - m_waveStartedMs}, {"usage", m_waveUsage},
               {"tasks_in_wave", m_waveTaskCount}, {"best_rev", m_state.bestRev}, {"status", status}});
    }
    m_state.status = status;
    m_state.stopReason = reason;
    event(QStringLiteral("orchestration.run_finished"), QStringLiteral("run:%1").arg(m_state.runId),
          QJsonObject{ { "run_id", m_state.runId }, { "state", status } });
    persist();
    const bool preserveSharedPool = (m_opts.sharedPool != nullptr);
    if (preserveSharedPool) {
        // Harvest completed/failed non-busy warm slot-* workers before evicting epoch-scoped pool keys.
        for (auto it = prevTaskPoolKeys.cbegin(); it != prevTaskPoolKeys.cend(); ++it) {
            const QString &tid = it.key();
            const QString &pk = it.value();
            if (!pk.startsWith(QLatin1String("slot-")) || !m_pool.isWarm(pk) || m_pool.isBusy(pk))
                continue;
            const TaskRecord *t = m_graph.find(tid);
            if (!t || (t->status != QLatin1String("completed") && t->status != QLatin1String("failed")))
                continue;
            if (m_taskSlots.contains(tid)) {
                workspace::Slot sl = m_taskSlots.take(tid);
                if (sl.valid())
                    m_idleWarmSlots.insert(sl.number, sl);
            }
        }
        const QStringList allKeys = m_pool.keys();
        for (const QString &k : allKeys) {
            if (!k.startsWith(QLatin1String("slot-")) || m_pool.isBusy(k) || !m_pool.isWarm(k))
                m_pool.evict(k);
        }
        m_pool.clearIdleCallbacks();
    } else {
        m_pool.shutdownAll();
    }
    // Verification/metric/git tasks run inside task slots; stop them before the cleanup worker checks the folders.
    const auto childTasks = findChildren<goals::ProcessTask *>(QString(), Qt::FindDirectChildrenOnly);
    for (goals::ProcessTask *task : childTasks)
        task->cancel();
    m_hub.stop();
    say(QStringLiteral("Run %1 encerrado (%2): %3").arg(m_state.runId, status, reason));
    if (m_opts.conversation || m_state.repoRoot.isEmpty()) {
        for (auto it = m_taskSlots.cbegin(); it != m_taskSlots.cend(); ++it)
            workspace::releaseSlot(it.value(), QString());
        m_taskSlots.clear();
        if (m_lock)
            m_lock->unlock();
        emit finished(m_storageFailed ? int(ExitSetupFailed) : exitCode);
        return;
    }
    QSet<int> preservedSlotNums;
    QHash<int, workspace::Slot> idleToRelease;
    if (preserveSharedPool && m_opts.sharedIdleSlots) {
        QSet<int> warmSlotNums;
        for (const QString &k : m_pool.keys()) {
            if (k.startsWith(QLatin1String("slot-")) && m_pool.isWarm(k) && !m_pool.isBusy(k)) {
                bool ok = false;
                const int num = k.section(QLatin1Char('|'), 0, 0).mid(5).toInt(&ok);
                if (ok)
                    warmSlotNums.insert(num);
            }
        }
        for (auto it = m_idleWarmSlots.begin(); it != m_idleWarmSlots.end(); ++it) {
            if (warmSlotNums.contains(it.key())) {
                m_opts.sharedIdleSlots->insert(it.key(), it.value());
                preservedSlotNums.insert(it.key());
            } else {
                idleToRelease.insert(it.key(), it.value());
            }
        }
        m_idleWarmSlots.clear();
    } else {
        idleToRelease = std::exchange(m_idleWarmSlots, {});
    }
    // Nothing stays on the disk: the result is in the refs of the run (ADR-0023). Git refuses to remove a checkout that
    // has something else, and then it stays.
    util::runInWorker(this, [repo = m_state.repoRoot, integration = m_integrationDir, slotsRoot = m_opts.slotsFolder,
                             held = std::exchange(m_taskSlots, {}),
                             idleHeld = std::move(idleToRelease),
                             preservedSlotNums,
                             holding = m_runDir + QStringLiteral("/kept")]() mutable {
        for (auto it = held.cbegin(); it != held.cend(); ++it)
            workspace::releaseSlot(it.value(), QString());
        held.clear();
        for (auto it = idleHeld.cbegin(); it != idleHeld.cend(); ++it)
            workspace::releaseSlot(it.value(), QString());
        idleHeld.clear();
        QStringList left;
        QString why;
        if (QFileInfo::exists(integration)) {
            // Agent processes were just killed; give sandbox children a moment to leave their cwd/fds.
            for (int i = 0; i < 50 && !workspace::processUsing(integration).isEmpty(); ++i)
                QThread::msleep(100);
            const workspace::Removal r = workspace::removeWorktree(integration, holding);
            if (!r.ok)
                left << QStringLiteral("%1 (%2)").arg(integration, r.reason);
        }
        const QString folder = workspace::slotFolder(slotsRoot, repo);
        for (const QFileInfo &s : QDir(folder).entryInfoList({ QStringLiteral("zabot-slot-*") }, QDir::Dirs | QDir::NoDotAndDotDot)) {
            bool ok = false;
            const int num = s.fileName().mid(11).toInt(&ok);
            if (ok && preservedSlotNums.contains(num))
                continue;
            if (workspace::discardIdleSlot(s.absoluteFilePath(), holding, &why) < 0)
                left << QStringLiteral("%1 (%2)").arg(s.absoluteFilePath(), why);
        }
        return left;
    }, [this, exitCode](const QStringList &left) {
        for (const QString &l : left)
            say(QStringLiteral("  pasta mantida: %1").arg(l));
        if (m_lock)
            m_lock->unlock();
        emit finished(m_storageFailed ? int(ExitSetupFailed) : exitCode);
    });
}

} // namespace zabot::orchestrator
