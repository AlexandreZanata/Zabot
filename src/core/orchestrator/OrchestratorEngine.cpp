#include "OrchestratorEngine.h"

#include "../goals/Git.h"
#include "../goals/GoalControl.h"
#include "../goals/ProcessTask.h"
#include "../goals/RunStore.h"
#include "../goals/Sandbox.h"
#include "../workspace/WorkspaceManager.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUuid>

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
    : QObject(parent), m_cfg(std::move(cfg)), m_opts(std::move(opts))
{
    if (!m_opts.goalOverride.isEmpty())
        m_cfg.goal = m_opts.goalOverride;
    m_deadlineTimer.setSingleShot(true);
    connect(&m_deadlineTimer, &QTimer::timeout, this, [this]() {
        requestStop(QStringLiteral("limite de horas (limits.max_hours) atingido"), QStringLiteral("limit_reached"));
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this]() { onControlChanged(); });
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

    m_pool.setMaxWarm(m_cfg.maxWarmSessions);
    m_pool.setIdleTtlMs(qint64(m_cfg.idleTtlS) * 1000);

    connect(&m_pool, &pool::AgentPool::sessionOpened, this, [this](const QString &key, const QString &profileId, bool resumed) {
        m_router.setWarm(profileId, true);
        event(QStringLiteral("execution.session_opened"), QStringLiteral("session:%1").arg(key),
              QJsonObject{ { "session_id", key }, { "agent_id", profileId }, { "resumed", resumed } });
    });
    connect(&m_pool, &pool::AgentPool::sessionClosed, this, [this](const QString &key, const QString &reason) {
        event(QStringLiteral("execution.session_closed"), QStringLiteral("session:%1").arg(key),
              QJsonObject{ { "session_id", key }, { "reason", reason } });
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
    m_pool.shutdownAll();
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
    if (m_cfg.goal.trimmed().isEmpty()) {
        if (error) *error = QStringLiteral("A meta (goal) está vazia.");
        return false;
    }
    const QString root = runsRoot();
    QDir().mkpath(root);
    const QString runId = m_opts.runId.isEmpty() ? newRunId(m_cfg.name) : m_opts.runId;
    m_runDir = root + QLatin1Char('/') + runId;
    m_integrationDir = m_runDir + QStringLiteral("/integration");

    if (m_opts.resume) {
        const auto loaded = OrchestratorStore::loadState(m_runDir);
        if (!loaded) {
            if (error) *error = QStringLiteral("Run %1 não encontrado em %2.").arg(runId, m_runDir);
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
        m_store = std::make_unique<OrchestratorStore>(m_runDir);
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
        m_state.targetRef = QStringLiteral("refs/heads/zabot/run/%1/head").arg(runId);
        m_state.status = QStringLiteral("running");
        m_state.bootEpoch = 1;
        m_state.createdAtMs = nowMs();
        m_state.updatedAtMs = m_state.createdAtMs;
        m_store = std::make_unique<OrchestratorStore>(m_runDir);
    }

    QDir().mkpath(m_runDir + QStringLiteral("/control"));
    QDir().mkpath(m_runDir + QStringLiteral("/logs"));
    QDir().mkpath(m_runDir + QStringLiteral("/workspaces"));

    m_lock = std::make_unique<QLockFile>(m_runDir + QStringLiteral("/run.lock"));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0)) {
        if (error) *error = QStringLiteral("Outro processo já está executando o run %1.").arg(runId);
        return false;
    }

    QString hubErr;
    const QString sockPath = m_runDir + QStringLiteral("/hub.sock");
    if (!m_hub.start(sockPath, true, &hubErr)) {
        if (error) *error = hubErr;
        return false;
    }

    m_orchPrincipal = m_hub.createPrincipal(QStringLiteral("principal:orchestrator"), QString(),
                                            QStringLiteral("orchestrator"), 0);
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

    m_startedMs = nowMs();
    if (m_cfg.maxHours > 0.0)
        m_deadlineTimer.start(int(qMin<qint64>(qint64(m_cfg.maxHours * 3600000.0), 86400000)));

    QTimer::singleShot(0, this, [this]() { prepare(); });
    return true;
}

void OrchestratorEngine::prepare()
{
    workspace::WorktreeManager::resolveRepo(this, m_cfg.projectPath,
                                            [this](bool ok, const QString &repoRoot, const QString &headRev, const QString &err) {
        if (!ok) {
            finishRun(QStringLiteral("failed"), err, ExitSetupFailed);
            return;
        }
        m_state.repoRoot = repoRoot;
        const QString rel = QDir(repoRoot).relativeFilePath(m_cfg.projectPath);
        m_state.projectRel = (rel == QLatin1String(".")) ? QString() : rel;

        auto afterBase = [this](const QString &baseCommit) {
            if (m_state.targetRev.isEmpty())
                m_state.targetRev = baseCommit;
            goals::git::run(this, m_state.repoRoot,
                            { QStringLiteral("update-ref"), m_state.targetRef, m_state.targetRev },
                            [this](const goals::ProcessResult &ru) {
                if (!ru.ok()) {
                    finishRun(QStringLiteral("failed"),
                              QStringLiteral("Falha ao criar branch de integração: %1").arg(QString::fromUtf8(ru.output).trimmed()),
                              ExitSetupFailed);
                    return;
                }
                ensureIntegrationCheckout([this](bool cok, const QString &cerr) {
                    if (!cok) {
                        finishRun(QStringLiteral("failed"), cerr, ExitSetupFailed);
                        return;
                    }
                    event(QStringLiteral("orchestration.run_started"), QStringLiteral("run:%1").arg(m_state.runId),
                          QJsonObject{ { "run_id", m_state.runId }, { "project_id", m_state.repoRoot },
                                       { "title", m_cfg.name }, { "origin", m_opts.resume ? "resume" : "orchestrator" } });
                    persist();
                    say(QStringLiteral("Run %1 pronto em %2 (base %3).")
                                .arg(m_state.runId, m_state.targetRef, m_state.targetRev.left(12)));
                    if (m_opts.resume)
                        scheduleReadyTasks();
                    startOrchestratorTurn(initialOrchestratorPrompt());
                });
            });
        };

        if (m_opts.resume && !m_state.targetRev.isEmpty()) {
            afterBase(m_state.targetRev);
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
                                                      bool isCommand) const
{
    goals::SandboxPolicy pol;
    pol.enabled = m_cfg.sandboxEnabled();
    pol.hideHome = m_cfg.sandbox.hideHome;
    pol.network = isCommand ? m_cfg.sandbox.commandNetwork : m_cfg.sandbox.agentNetwork;
    pol.toolchains = m_cfg.sandbox.toolchains;
    pol.useZabotSandbox = true;
    pol.allowHosts = m_cfg.sandbox.allowHosts;
    pol.failClosedNetwork = m_cfg.sandbox.failClosedNetwork;
    if (!isCommand) {
        pol.proxyUrl = m_proxyUrl;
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
        for (const QString &w : goals::sandbox::agentWritable(profile.agent))
            pol.writable << w;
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
    }
    if (!cwd.isEmpty())
        pol.writable << cwd;
    return pol;
}

QProcessEnvironment OrchestratorEngine::commandEnv() const
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("ZABOT_RUN_ID"), m_state.runId);
    return env;
}

QString OrchestratorEngine::orchestratorSystemPrompt() const
{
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
    s += QStringLiteral("## Estado inicial\n- run_id: `%1`\n- branch de integração: `%2` (`%3`)\n- integração automática: %4\n")
            .arg(m_state.runId, m_state.targetRef, m_state.targetRev.left(12),
                 m_cfg.autoIntegrate ? QStringLiteral("ligada") : QStringLiteral("desligada"));
    if (!m_cfg.verifyCommand.isEmpty())
        s += QStringLiteral("- comando de verificação: `%1`\n").arg(m_cfg.verifyCommand);
    if (!m_cfg.metricCommand.isEmpty())
        s += QStringLiteral("- métrica: `%1` (%2%3)\n")
                .arg(m_cfg.metricCommand,
                     m_cfg.metricDirection == goals::Direction::Minimize ? QStringLiteral("minimizar") : QStringLiteral("maximizar"),
                     m_cfg.metricTarget ? QStringLiteral(", alvo ") + QString::number(*m_cfg.metricTarget) : QString());
    s += QStringLiteral("\n## Agentes disponíveis\n");
    for (const router::ProfileEntry &e : m_cfg.profiles) {
        s += QStringLiteral("- `%1` (%2%3)\n")
                .arg(e.profile.id, e.profile.agent,
                     e.profile.model.isEmpty() ? QString() : QStringLiteral(" · ") + e.profile.model);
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
    QString s = QStringLiteral("## Atualização do grafo (branch `%1` em `%2`)\n")
            .arg(m_state.targetRef, m_state.targetRev.left(12));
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
    s += QStringLiteral("\nRevise os resultados, crie novas tarefas se necessário (correção, revisão, integração) ou conclua com o resumo final em PT-BR.");
    return s;
}

void OrchestratorEngine::startOrchestratorTurn(const QString &prompt)
{
    if (m_finished || m_stopRequested || m_orchBusy)
        return;
    if (m_state.orchestratorTurns >= m_cfg.maxOrchestratorTurns) {
        finishRun(QStringLiteral("limit_reached"),
                  QStringLiteral("limite de turnos do orquestrador (%1) atingido").arg(m_cfg.maxOrchestratorTurns),
                  ExitLimit);
        return;
    }
    const router::Strategy orchStrat = m_router.roleStrategy(m_cfg.orchestratorRole, router::Strategy::Failover);
    QString profileId;
    if (orchStrat == router::Strategy::Auto) {
        const router::RoutingDecision dec = m_router.selectDetailed({ m_cfg.orchestratorRole, m_state.orchestratorTurns, {}, {}, {}, {}, orchStrat });
        if (dec.found) {
            profileId = dec.selectedProfile;
            m_orchEffort = dec.selectedEffort;
            event(QStringLiteral("router.decision_recorded"), QStringLiteral("run:%1").arg(m_state.runId), dec.toJson());
        }
    } else {
        m_orchEffort.clear();
        profileId = m_router.select({ m_cfg.orchestratorRole, m_state.orchestratorTurns, {}, {}, {}, {}, orchStrat });
    }
    const router::ProfileEntry *entry = m_router.profile(profileId);
    if (!entry) {
        finishRun(QStringLiteral("failed"),
                  QStringLiteral("Nenhum agente disponível para o papel de orquestrador (%1).").arg(m_cfg.orchestratorRole),
                  ExitSetupFailed);
        return;
    }

    ++m_state.orchestratorTurns;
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
    sc.sandbox = buildSandbox(entry->profile, m_integrationDir);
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
    };

    m_router.setBusyDelta(profileId, 1);
    say(QStringLiteral("Orquestrador (%1) — turno %2").arg(profileId).arg(m_state.orchestratorTurns));
    m_pool.runTurn(sc, prompt, m_cfg.turnTimeoutS * 1000, m_cfg.maxToolCalls,
                   [this, profileId](const pool::TurnResult &r) {
        m_router.setBusyDelta(profileId, -1);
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
        onOrchestratorTurn(r);
    });
}

void OrchestratorEngine::onOrchestratorTurn(const pool::TurnResult &r)
{
    m_orchBusy = false;
    m_bus.setRecipientState(m_orchPrincipal.principalId, true, false);
    if (m_finished)
        return;
    if (m_stopRequested || r.kind == pool::TurnResult::Kind::Cancelled) {
        finishRun(m_stopStatus.isEmpty() ? QStringLiteral("stopped") : m_stopStatus,
                  m_stopReason.isEmpty() ? QStringLiteral("parado") : m_stopReason,
                  m_stopStatus == QLatin1String("limit_reached") ? ExitLimit : ExitStopped);
        return;
    }
    if (!r.ok()) {
        say(QStringLiteral("Turno do orquestrador falhou (%1): %2").arg(QLatin1String(pool::TurnResult::kindName(r.kind)), r.error));
        // Failover if another orchestrator profile is available.
        const QString alt = m_router.select({ m_cfg.orchestratorRole, m_state.orchestratorTurns, {}, {}, {}, {},
                                              router::Strategy::Failover });
        if (!alt.isEmpty() && m_state.orchestratorTurns < m_cfg.maxOrchestratorTurns) {
            startOrchestratorTurn(wakeupOrchestratorPrompt());
            return;
        }
        finishRun(QStringLiteral("failed"), r.error, ExitFailed);
        return;
    }

    m_lastOrchText = r.text;
    m_state.finalSummary = r.text;
    persist();

    if (m_graph.activeCount() > 0 || m_graph.queuedCount() > 0) {
        say(QStringLiteral("Orquestrador aguardando tarefas ativas (%1 em execução, %2 na fila).")
                    .arg(m_graph.activeCount()).arg(m_graph.queuedCount()));
        scheduleReadyTasks();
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
                m_state.bestMetric = *val;
                persist();
                say(QStringLiteral("Métrica na integração: %1").arg(*val));
                if (m_cfg.metricTarget && hitsMetricTarget(*val)) {
                    finishRun(QStringLiteral("goal_met"),
                              QStringLiteral("Meta atingida (%1 vs alvo %2).").arg(*val).arg(*m_cfg.metricTarget),
                              ExitCompleted);
                    return;
                }
                if (m_state.orchestratorTurns < m_cfg.maxOrchestratorTurns) {
                    m_lastWaveNote = QStringLiteral("Métrica medida em `%1`: %2 (ainda não atingiu o alvo %3).")
                            .arg(m_state.targetRef.left(40)).arg(*val)
                            .arg(m_cfg.metricTarget ? QString::number(*m_cfg.metricTarget) : QStringLiteral("—"));
                    startOrchestratorTurn(wakeupOrchestratorPrompt());
                    return;
                }
            } else {
                say(QStringLiteral("Falha ao medir métrica: %1").arg(err));
            }
            finishRun(QStringLiteral("completed"), QStringLiteral("Todas as tarefas concluídas."), ExitCompleted);
        });
        return;
    }
    finishRun(QStringLiteral("completed"), QStringLiteral("Todas as tarefas concluídas."), ExitCompleted);
}

void OrchestratorEngine::maybeWakeOrchestrator()
{
    if (m_finished || m_stopRequested || m_orchBusy)
        return;
    if (m_graph.activeCount() == 0 && m_graph.queuedCount() == 0)
        startOrchestratorTurn(wakeupOrchestratorPrompt());
}

void OrchestratorEngine::sendUserPrompt(const QString &prompt)
{
    if (m_finished || m_stopRequested)
        return;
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
        for (const TaskRecord &t : m_graph.readyTasks()) {
            if (running >= m_cfg.maxConcurrent)
                break;
            startTask(t.taskId);
            ++running;
            changed = true;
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
        profileId = m_router.select(req);
        if (profileId.isEmpty() && !excludeProviders.isEmpty()) {
            // Relax diversity if no second provider is available.
            req.excludeProviders.clear();
            profileId = m_router.select(req);
        }
    }
    if (profileId.isEmpty()) {
        failTask(taskId, QStringLiteral("Nenhum agente disponível para o papel \"%1\".").arg(t->role));
        return;
    }

    const router::ProfileEntry *entry = m_router.profile(profileId);
    t->status = QStringLiteral("working");
    t->substatus = QStringLiteral("running");
    t->assignedProfile = profileId;
    t->assignedAgent = entry->profile.agent;
    t->assignedAccount = entry->account;
    t->bootEpoch = m_state.bootEpoch;
    t->baseRev = m_state.targetRev;
    t->updatedAtMs = nowMs();
    ++t->attempts;

    const hub::Principal p = m_hub.createPrincipal(QStringLiteral("principal:%1").arg(taskId), taskId,
                                                   t->role, t->depth);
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

    const bool needsWorktree = (t->workspaceMode == QLatin1String("new")) && (t->role != QLatin1String("review"));
    if (!needsWorktree) {
        t->worktreePath = m_integrationDir;
        notifyWaiters(taskId);
        runTaskAgent(taskId, taskUserPrompt(*t));
        return;
    }

    const QString wtPath = m_runDir + QStringLiteral("/workspaces/") + taskId;
    const QString branch = QStringLiteral("refs/heads/zabot/run/%1/%2").arg(m_state.runId, taskId);
    workspace::WorktreeManager::ensureWorktree(this, m_state.repoRoot, wtPath, branch, m_state.targetRev,
                                               [this, taskId](bool ok, const workspace::WorktreeInfo &info, const QString &err) {
        if (m_finished || m_stopRequested)
            return;
        TaskRecord *rec = m_graph.find(taskId);
        if (!rec || rec->isTerminal())
            return;
        if (!ok) {
            failTask(taskId, err);
            return;
        }
        rec->worktreePath = info.path;
        rec->branchRef = info.branch;
        event(QStringLiteral("workspaces.workspace_ready"), QStringLiteral("task:%1").arg(taskId),
              QJsonObject{ { "workspace_id", taskId }, { "root_path", info.path },
                           { "base_ref", info.baseRev }, { "branch_name", info.branch } });
        notifyWaiters(taskId);
        persist();
        runTaskAgent(taskId, taskUserPrompt(*rec));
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
        s += QStringLiteral("Você está no seu próprio worktree git isolado. Faça as alterações mínimas e corretas e termine com um resumo curto em PT-BR.\n");
    return s;
}

QString OrchestratorEngine::taskUserPrompt(const TaskRecord &t) const
{
    QString s = t.prompt + QLatin1Char('\n');
    if (!t.dependsOn.isEmpty()) {
        s += QStringLiteral("\n## Contexto das dependências concluídas\n");
        for (const QString &depId : t.dependsOn) {
            if (const TaskRecord *d = m_graph.find(depId)) {
                s += QStringLiteral("- `%1` (%2): branch `%3` · %4\n")
                        .arg(d->taskId, d->title, d->branchRef, d->summary.left(600));
            }
        }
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
    const QString poolKey = assignedEffort.isEmpty()
        ? QStringLiteral("%1|%2").arg(taskId, t->assignedProfile)
        : QStringLiteral("%1|%2|%3").arg(taskId, t->assignedProfile, assignedEffort);
    t->warmStart = m_pool.isWarm(poolKey);
    m_bus.setRecipientState(p.principalId, t->warmStart, true);

    pool::SessionConfig sc;
    sc.key = poolKey;
    sc.profile = entry->profile;
    if (!assignedEffort.isEmpty() && (sc.profile.effort.isEmpty() || sc.profile.effort == QLatin1String("auto")))
        sc.profile.effort = assignedEffort;
    sc.cwd = t->worktreePath;
    sc.logPath = m_runDir + QStringLiteral("/logs/task-%1-%2.log").arg(taskId, t->assignedProfile);
    sc.systemPrompt = taskSystemPrompt(*t);
    sc.allowPermissions = m_cfg.allowPermissions;
    sc.sandbox = buildSandbox(entry->profile, t->worktreePath);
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
    };

    const QString profileId = t->assignedProfile;
    m_router.setBusyDelta(profileId, 1);
    const int timeoutMs = (t->budget.maxMinutes > 0 ? t->budget.maxMinutes * 60 : m_cfg.turnTimeoutS) * 1000;
    m_pool.runTurn(sc, prompt, timeoutMs, m_cfg.maxToolCalls,
                   [this, taskId, profileId](const pool::TurnResult &r) {
        m_router.setBusyDelta(profileId, -1);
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
    t->updatedAtMs = nowMs();
    event(QStringLiteral("orchestration.turn_recorded"), QStringLiteral("task:%1").arg(taskId),
          QJsonObject{ { "task_id", taskId }, { "session_id", QStringLiteral("%1|%2").arg(taskId, t->assignedProfile) },
                       { "turn_number", t->attempts }, { "tokens", r.usage } });

    if (m_stopRequested || r.kind == pool::TurnResult::Kind::Cancelled) {
        failTask(taskId, QStringLiteral("Cancelado pelo responsável."));
        return;
    }
    if (!r.ok()) {
        // Retry once on another profile when available (failover).
        if (t->attempts < 2) {
            const QString alt = m_router.select({ t->role, int(t->seq) + t->attempts, {}, { t->assignedProfile }, {}, {},
                                                  router::Strategy::Failover });
            if (!alt.isEmpty()) {
                event(QStringLiteral("agents.failed_over"), QStringLiteral("task:%1").arg(taskId),
                      QJsonObject{ { "task_id", taskId }, { "from_agent", t->assignedProfile },
                                   { "to_agent", alt }, { "reason", r.error } });
                t->assignedProfile = alt;
                t->assignedAgent = m_router.profile(alt)->profile.agent;
                ++t->attempts;
                runTaskAgent(taskId, taskUserPrompt(*t));
                return;
            }
        }
        failTask(taskId, r.error.isEmpty() ? QString::fromLatin1(pool::TurnResult::kindName(r.kind)) : r.error);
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
    const QString cpRef = QStringLiteral("refs/zabot/cp/%1/%2/%3").arg(m_state.runId, taskId).arg(t->attempts);
    workspace::WorktreeManager::verifyGitLink(m_state.repoRoot, t->worktreePath);
    workspace::CheckpointService::createCheckpoint(this, t->worktreePath, cpRef,
                                                   QStringLiteral("zabot checkpoint %1 turn %2").arg(taskId).arg(t->attempts),
                                                   [this, taskId, cpRef](bool cpOk, const QString &cpCommit, const QString &) {
        TaskRecord *rec = m_graph.find(taskId);
        if (!rec || rec->isTerminal())
            return;
        if (cpOk) {
            rec->lastCheckpointRef = cpRef;
            event(QStringLiteral("workspaces.checkpoint_created"), QStringLiteral("task:%1").arg(taskId),
                  QJsonObject{ { "checkpoint_id", cpRef }, { "revision", cpCommit }, { "turn_number", rec->attempts } });
        }
        workspace::WorktreeManager::commitAll(this, rec->worktreePath,
                                              QStringLiteral("zabot(%1): %2").arg(taskId, rec->title),
                                              [this, taskId](bool ok, bool hasChanges, const QString &commit, const QString &err) {
            TaskRecord *r2 = m_graph.find(taskId);
            if (!r2 || r2->isTerminal())
                return;
            if (!ok) {
                failTask(taskId, QStringLiteral("Falha ao commitar alterações: %1").arg(err));
                return;
            }
            r2->headCommit = commit;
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
                if (!hasChanges || !m_cfg.autoIntegrate) {
                    completeTask(taskId, r3->summary);
                    return;
                }
                workspace::WorktreeManager::diffStat(this, m_state.repoRoot, r3->baseRev, r3->headCommit,
                                                     [this, taskId](bool, const QString &stat) {
                    if (TaskRecord *r4 = m_graph.find(taskId))
                        r4->diffStat = stat;
                    integrateTask(taskId, 0);
                });
            };
            if (r2->verify && !m_cfg.verifyCommand.isEmpty())
                runVerify(taskId, r2->worktreePath, afterVerify);
            else
                afterVerify(true, QString());
        });
    });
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
    notifyWaiters(taskId);
    emitPlan();
    persist();
    scheduleReadyTasks();
}

void OrchestratorEngine::runMetricCheck(std::function<void(bool, std::optional<double>, const QString &)> done)
{
    QString program = QStringLiteral("/bin/sh");
    QStringList args{ QStringLiteral("-c"), m_cfg.metricCommand };
    QProcessEnvironment env = commandEnv();
    const goals::SandboxPolicy pol = buildSandbox({}, m_integrationDir, true);
    if (pol.enabled)
        goals::sandbox::wrap(pol, env, &program, &args);
    goals::ProcessTask::Options o;
    o.program = program;
    o.args = args;
    o.cwd = m_integrationDir;
    o.timeoutMs = m_cfg.metricTimeoutS * 1000;
    o.env = env;
    o.logPath = m_runDir + QStringLiteral("/logs/metric-turn-%1.log").arg(m_state.orchestratorTurns);
    goals::ProcessTask::start(this, o, [this, done](const goals::ProcessResult &r) {
        if (!r.ok()) {
            done(false, std::nullopt, r.describe());
            return;
        }
        const QRegularExpression re(m_cfg.metricPattern, QRegularExpression::MultilineOption);
        auto it = re.globalMatch(QString::fromUtf8(r.output));
        std::optional<double> last;
        while (it.hasNext()) {
            const auto m = it.next();
            bool ok = false;
            const double v = m.captured(1).toDouble(&ok);
            if (ok)
                last = v;
        }
        if (!last)
            done(false, std::nullopt, QStringLiteral("Padrão da métrica não encontrado na saída."));
        else
            done(true, last, QString());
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
    t.idempotencyKey = args.value("idempotency_key").toString().trimmed();
    for (const QJsonValue &dv : args.value("depends_on").toArray())
        t.dependsOn << dv.toString();

    const auto res = m_graph.addTask(t, m_cfg.maxTasks);
    if (!res.ok) {
        reply(false, res.error, {});
        return;
    }
    if (!res.deduplicated) {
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
        arr.append(QJsonObject{ { "task_id", t->taskId }, { "status", t->status },
                                { "substatus", t->substatus }, { "agent", t->assignedAgent } });
        lines << QStringLiteral("%1: %2 (%3)").arg(t->taskId, t->status, t->assignedProfile);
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
    const int timeoutS = qBound(1, args.value("timeout_s").toInt(60), 60);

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
        if (!t->error.isEmpty())
            out.insert("error", t->error);
        if (!diffText.isEmpty())
            out.insert("diff", diffText);
        QString txt = QStringLiteral("Tarefa %1 [%2]\nResumo: %3")
                .arg(t->taskId, t->status, !t->error.isEmpty() ? t->error : t->summary);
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
            m_pool.cancelTurn(QStringLiteral("%1|%2").arg(cid, t->assignedProfile));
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
    if (m_store)
        m_store->saveState(m_state);
}

void OrchestratorEngine::event(const QString &type, const QString &stream, const QJsonObject &payload)
{
    if (m_store)
        m_store->appendEvent(type, stream, payload);
    if (m_eventSink)
        m_eventSink(type, stream, payload);
}

void OrchestratorEngine::say(const QString &line)
{
    emit log(line);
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
    m_pool.shutdownAll();
    finishRun(status, reason, status == QLatin1String("limit_reached") ? ExitLimit : ExitStopped);
}

void OrchestratorEngine::finishRun(const QString &status, const QString &reason, int exitCode)
{
    if (m_finished)
        return;
    m_finished = true;
    m_deadlineTimer.stop();
    m_state.status = status;
    m_state.stopReason = reason;
    event(QStringLiteral("orchestration.run_finished"), QStringLiteral("run:%1").arg(m_state.runId),
          QJsonObject{ { "run_id", m_state.runId }, { "state", status } });
    persist();
    m_pool.shutdownAll();
    m_hub.stop();
    if (m_lock)
        m_lock->unlock();
    say(QStringLiteral("Run %1 encerrado (%2): %3").arg(m_state.runId, status, reason));
    emit finished(exitCode);
}

} // namespace zabot::orchestrator
