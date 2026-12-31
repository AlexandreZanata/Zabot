#include "AgentPool.h"

#include "../AcpClient.h"
#include "../accounts/AccountEnv.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>

namespace zabot::pool {

namespace {

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

void appendLog(const QString &path, const QString &text)
{
    if (path.isEmpty())
        return;
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (f.open(QIODevice::Append))
        f.write(text.toUtf8());
}

} // namespace

const char *TurnResult::kindName(Kind k)
{
    switch (k) {
    case Kind::Ok: return "ok";
    case Kind::Failed: return "failed";
    case Kind::Quota: return "quota";
    case Kind::Timeout: return "timeout";
    case Kind::Cancelled: return "cancelled";
    case Kind::Exited: return "exited";
    }
    return "failed";
}

QJsonObject TurnResult::metrics() const
{
    QJsonObject m;
    m.insert("duration_ms", double(durationMs));
    if (firstEventMs >= 0)
        m.insert("first_event_ms", double(firstEventMs));
    if (firstTextMs >= 0)
        m.insert("first_text_ms", double(firstTextMs));
    m.insert("tool_calls", toolCalls);
    m.insert("warm", warm);
    if (initAttempts > 1)
        m.insert("init_attempts", initAttempts);
    m.insert("dispatch_latency_us", double(dispatchLatencyUs));
    if (stepBudgetExceeded)
        m.insert("step_budget_exceeded", true);
    if (!model.isEmpty())
        m.insert("model", model);
    static const QList<QPair<const char *, const char *>> kUsageKeys{
        { "inputTokens", "input_tokens" }, { "outputTokens", "output_tokens" },
        { "thoughtTokens", "thought_tokens" }, { "cachedReadTokens", "cached_read_tokens" },
        { "totalTokens", "total_tokens" } };
    for (const auto &kv : kUsageKeys) {
        if (usage.contains(QLatin1String(kv.first)))
            m.insert(QLatin1String(kv.second), usage.value(QLatin1String(kv.first)).toDouble());
    }
    return m;
}

AgentPool::AgentPool(QObject *parent) : QObject(parent) {}

AgentPool::~AgentPool()
{
    shutdownAll();
}

bool AgentPool::looksLikeQuota(const QString &text)
{
    static const QRegularExpression re(
            QStringLiteral("rate.?limit|usage limit|quota|\\b429\\b|too many requests|limite de uso|"
                           "insufficient_quota|credit balance|out of credits|hit your limit"),
            QRegularExpression::CaseInsensitiveOption);
    return re.match(text).hasMatch();
}

bool AgentPool::looksLikeTransientInit(const QString &text)
{
    static const QRegularExpression re(
            QStringLiteral("init(?:ialize)?\\s*timeout|tempo limite.*inicializ|failedtostart|"
                           "session/new.*timeout|econnreset|temporarily unavailable"),
            QRegularExpression::CaseInsensitiveOption);
    return re.match(text).hasMatch();
}

bool AgentPool::isWarm(const QString &key) const
{
    const Entry *e = m_entries.value(key);
    return e && e->client && e->client->isRunning() && e->client->isReady();
}

bool AgentPool::isBusy(const QString &key) const
{
    const Entry *e = m_entries.value(key);
    return e && e->busy();
}

int AgentPool::warmCount() const
{
    int count = 0;
    for (const Entry *e : m_entries) {
        if (e->client && e->client->isRunning())
            ++count;
    }
    return count;
}

int AgentPool::busyCount() const
{
    int count = 0;
    for (const Entry *e : m_entries) {
        if (e->busy())
            ++count;
    }
    return count;
}

QString AgentPool::sessionId(const QString &key) const
{
    const Entry *e = m_entries.value(key);
    return (e && e->client) ? e->client->sessionId() : QString();
}

AgentPool::Entry *AgentPool::ensureEntry(const SessionConfig &cfg)
{
    Entry *e = m_entries.value(cfg.key);
    if (!e) {
        e = new Entry;
        e->key = cfg.key;
        e->cfg = cfg;
        e->turnTimer = new QTimer(this);
        e->turnTimer->setSingleShot(true);
        e->cancelGrace = new QTimer(this);
        e->cancelGrace->setSingleShot(true);
        e->idleTimer = new QTimer(this);
        e->idleTimer->setSingleShot(true);
        e->retryTimer = new QTimer(this);
        e->retryTimer->setSingleShot(true);
        connect(e->turnTimer, &QTimer::timeout, this, [this, e]() {
            if (!e->busy())
                return;
            e->timedOut = true;
            if (e->client)
                e->client->cancel();
            e->cancelGrace->start(15000);
        });
        connect(e->cancelGrace, &QTimer::timeout, this, [this, e]() {
            if (!e->busy())
                return;
            finishTurn(e,
                       e->timedOut ? TurnResult::Kind::Timeout : TurnResult::Kind::Cancelled,
                       e->stepBudgetExceeded
                               ? QStringLiteral("orçamento de passos (%1 chamadas de ferramenta) atingido")
                                         .arg(e->maxToolCalls)
                               : (e->timedOut ? QStringLiteral("o agente não terminou o turno no tempo limite")
                                              : QStringLiteral("cancelado")));
        });
        connect(e->idleTimer, &QTimer::timeout, this, [this, e]() {
            if (!e->busy())
                dropClient(e, QStringLiteral("idle_ttl"));
        });
        connect(e->retryTimer, &QTimer::timeout, this, [this, e]() {
            if (!e->busy() || e->cancelRequested)
                return;
            evictIfNeeded(e->key);
            spawnClient(e);
            if (!e->busy() || !e->client)
                return;
            e->turnTimer->start(qMax(1000, e->pendingTimeoutMs));
            QJsonObject block;
            block.insert(QStringLiteral("type"), QStringLiteral("text"));
            block.insert(QStringLiteral("text"), e->pendingPrompt);
            e->client->prompt(QJsonArray{ block });
        });
        m_entries.insert(cfg.key, e);
    } else {
        e->cfg = cfg;
    }
    return e;
}

void AgentPool::spawnClient(Entry *e)
{
    dropClient(e, QStringLiteral("respawn"));
    e->turnsInSession = 0;
    e->clientReady = false;
    auto *client = new AcpClient(this);
    e->client = client;

    auto markEvent = [e]() {
        if (e->busy() && e->firstEventMs < 0)
            e->firstEventMs = nowMs() - e->turnStartedMs;
    };
    connect(client, &AcpClient::sessionReady, this, [this, e, client](const QString &) {
        if (e->client != client)
            return;
        e->clientReady = true;
        emit sessionOpened(e->key, e->cfg.profile.id,
                           !e->cfg.resumeSessionId.isEmpty() && client->sessionId() == e->cfg.resumeSessionId);
        if (!e->busy())
            armIdleTimer(e);
    });
    connect(client, &AcpClient::chunk, this, [e, client, markEvent](const QString &t) {
        if (e->client != client)
            return;
        e->sawOutput = true;
        e->text += t;
        markEvent();
        if (e->busy() && e->firstTextMs < 0)
            e->firstTextMs = nowMs() - e->turnStartedMs;
        if (e->cfg.onChunk)
            e->cfg.onChunk(t);
    });
    connect(client, &AcpClient::thought, this, [e, client, markEvent](const QString &t) {
        if (e->client != client)
            return;
        e->sawOutput = true;
        markEvent();
        if (e->cfg.onThought)
            e->cfg.onThought(t);
    });
    connect(client, &AcpClient::toolCall, this, [e, client, markEvent](const QVariantMap &tool) {
        if (e->client != client)
            return;
        e->sawOutput = true;
        markEvent();
        ++e->toolCalls;
        appendLog(e->cfg.logPath, QStringLiteral("[ferramenta] %1 %2\n")
                                          .arg(tool.value("kind").toString(), tool.value("title").toString()));
        if (e->cfg.onToolActivity)
            e->cfg.onToolActivity(tool);
        if (e->busy() && e->maxToolCalls > 0 && e->toolCalls >= e->maxToolCalls && !e->timedOut) {
            e->timedOut = true;
            e->stepBudgetExceeded = true;
            client->cancel();
            e->cancelGrace->start(10000);
        }
    });
    connect(client, &AcpClient::toolUpdate, this, [e, client](const QVariantMap &tool) {
        if (e->client == client && e->cfg.onToolActivity)
            e->cfg.onToolActivity(tool);
    });
    connect(client, &AcpClient::planUpdated, this, [e, client](const QVariantList &entries) {
        if (e->client == client && e->cfg.onPlanUpdated)
            e->cfg.onPlanUpdated(entries);
    });
    connect(client, &AcpClient::promptUsage, this, [e, client](const QJsonObject &usage) {
        if (e->client == client)
            e->usage = usage;
    });
    connect(client, &AcpClient::configRejected, this,
            [this, e, client](const QString &id, const QString &value, const QString &message) {
        if (!e->busy() || e->client != client)
            return;
        finishTurn(e, TurnResult::Kind::Failed,
                   QStringLiteral("configuração \"%1\" = \"%2\" recusada: %3").arg(id, value, message));
    }, Qt::QueuedConnection);
    connect(client, &AcpClient::stderrText, this, [e](const QString &t) {
        e->stderrTail += t + QLatin1Char('\n');
        if (e->stderrTail.size() > 4000)
            e->stderrTail = e->stderrTail.right(4000);
    });
    connect(client, &AcpClient::permissionRequested, this, [e, client](qint64 id, const QVariantMap &req) {
        const QVariantList options = req.value("options").toList();
        QString chosen;
        const QStringList prefs = e->cfg.allowPermissions
                ? QStringList{ QStringLiteral("allow_always"), QStringLiteral("allow_once") }
                : QStringList{ QStringLiteral("reject_once"), QStringLiteral("reject_always") };
        for (const QString &kind : prefs) {
            for (const QVariant &ov : options) {
                const QVariantMap o = ov.toMap();
                if (o.value("kind").toString() == kind) {
                    chosen = o.value("optionId").toString();
                    break;
                }
            }
            if (!chosen.isEmpty())
                break;
        }
        client->replyPermission(id, chosen, chosen.isEmpty());
    });
    connect(client, &AcpClient::mcpToolCall, this,
            [e, client](const QString &token, const QString &name, const QJsonObject &args) {
        if (e->client != client)
            return;
        if (!e->cfg.onToolCall) {
            client->completeMcpToolCall(token, false, QStringLiteral("Nenhuma ferramenta registrada nesta sessão."));
            return;
        }
        QPointer<AcpClient> guard(client);
        e->cfg.onToolCall(name, args, [guard, token](bool ok, const QString &text, const QJsonObject &structured) {
            if (guard)
                guard->completeMcpToolCall(token, ok, text, structured, QByteArray());
        });
    });
    connect(client, &AcpClient::promptFinished, this, [this, e, client](const QString &stopReason) {
        if (!e->busy() || e->client != client)
            return;
        if (stopReason == QLatin1String("cancelled")) {
            finishTurn(e,
                       e->timedOut ? TurnResult::Kind::Timeout : TurnResult::Kind::Cancelled,
                       e->stepBudgetExceeded
                               ? QStringLiteral("orçamento de passos (%1 chamadas de ferramenta) atingido")
                                         .arg(e->maxToolCalls)
                               : (e->timedOut ? QStringLiteral("tempo limite do turno") : QStringLiteral("cancelado")),
                       stopReason);
            return;
        }
        if (stopReason == QLatin1String("refusal")) {
            finishTurn(e, TurnResult::Kind::Failed, QStringLiteral("o agente recusou o pedido"), stopReason);
            return;
        }
        if (e->text.size() < 600 && looksLikeQuota(e->text)) {
            finishTurn(e, TurnResult::Kind::Quota, e->text.trimmed(), stopReason);
            return;
        }
        finishTurn(e, TurnResult::Kind::Ok, QString(), stopReason);
    }, Qt::QueuedConnection);
    connect(client, &AcpClient::failed, this, [this, e, client](const QString &message) {
        if (!e->busy() || e->client != client)
            return;
        const bool quota = looksLikeQuota(message) || looksLikeQuota(e->stderrTail.right(1500));
        if (!quota && maybeRetryColdInit(e, message))
            return;
        finishTurn(e, quota ? TurnResult::Kind::Quota : TurnResult::Kind::Failed, message);
    }, Qt::QueuedConnection);
    connect(client, &AcpClient::exited, this, [this, e, client](int code) {
        if (!e->busy() || e->client != client)
            return;
        const bool quota = looksLikeQuota(e->stderrTail.right(1500));
        const QString msg = QStringLiteral("o processo do agente terminou (código %1)").arg(code);
        if (!quota && maybeRetryColdInit(e, msg))
            return;
        finishTurn(e, quota ? TurnResult::Kind::Quota : TurnResult::Kind::Exited, msg);
    }, Qt::QueuedConnection);

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PATH"), QStringLiteral("%1/.local/bin:%2").arg(QDir::homePath(), env.value("PATH")));
    for (auto it = e->cfg.profile.env.begin(); it != e->cfg.profile.env.end(); ++it)
        env.insert(it.key(), it.value());
    const QString accVar = accounts::envVariable(e->cfg.profile.agent);
    if (!e->cfg.profile.accountDir.isEmpty() && !accVar.isEmpty())
        env.insert(accVar, e->cfg.profile.accountDir);

    if (!e->cfg.cwd.isEmpty())
        client->setFsRoots({ e->cfg.cwd });
    client->setStrictModel(true);
    client->setNewSessionNote(e->cfg.newSessionNote);
    if (e->cfg.mayWrite) {
        client->setPolicyCheck([mayWrite = e->cfg.mayWrite](const QString &action, const QString &target, QString *reason) {
            return action != QLatin1String("fs.write") || mayWrite(target, reason);
        });
    }
    if (!e->cfg.mcpTools.isEmpty()) {
        client->setAcpMcpTools(e->cfg.mcpServerName, e->cfg.mcpTools);
        if (!e->cfg.mcpInstructions.isEmpty())
            client->setAcpMcpInstructions(e->cfg.mcpInstructions);
    }
    if (e->cfg.mcpServerFactory)
        client->setMcpServerFactory(e->cfg.mcpServerFactory);
    client->setExtraOptions(e->cfg.profile.options);
    client->connectSession(e->cfg.cwd, e->cfg.profile.model, e->cfg.profile.effort, e->cfg.profile.mode,
                           QJsonArray(), e->cfg.systemPrompt, e->cfg.resumeSessionId);

    QString program = e->cfg.profile.command;
    QStringList args = e->cfg.profile.args;
    if (e->cfg.sandbox.enabled) {
        goals::SandboxPolicy pol = e->cfg.sandbox;
        pol.cwd = e->cfg.cwd;
        goals::sandbox::wrap(pol, env, &program, &args);
    }
    appendLog(e->cfg.logPath, QStringLiteral("\n=== sessão pool: %1 (%2, modelo %3, %4) em %5 ===\n")
                                      .arg(e->cfg.profile.id, e->cfg.profile.command,
                                           e->cfg.profile.model.isEmpty() ? QStringLiteral("padrão") : e->cfg.profile.model,
                                           e->cfg.sandbox.enabled ? QStringLiteral("sandbox bwrap") : QStringLiteral("SEM sandbox"),
                                           e->cfg.cwd));
    client->start(program, args, e->cfg.cwd, env, e->cfg.logPath);
}

void AgentPool::dropClient(Entry *e, const QString &reason)
{
    if (!e || !e->client)
        return;
    e->idleTimer->stop();
    AcpClient *c = e->client;
    e->client = nullptr;
    c->disconnect(this);
    c->stopProcess();
    c->deleteLater();
    emit sessionClosed(e->key, reason);
}

void AgentPool::armIdleTimer(Entry *e)
{
    if (m_idleTtlMs > 0 && e && !e->busy() && e->client && e->client->isRunning())
        e->idleTimer->start(int(qMin<qint64>(m_idleTtlMs, 86400000)));
}

void AgentPool::evictIfNeeded(const QString &keepKey)
{
    while (warmCount() > m_maxWarm) {
        Entry *oldest = nullptr;
        for (Entry *e : m_entries) {
            if (e->key == keepKey || e->busy() || !e->client || !e->client->isRunning())
                continue;
            if (!oldest || e->lastUsedMs < oldest->lastUsedMs)
                oldest = e;
        }
        if (!oldest)
            break;
        dropClient(oldest, QStringLiteral("lru"));
    }
}

void AgentPool::prewarm(const SessionConfig &cfg)
{
    Entry *e = ensureEntry(cfg);
    e->lastUsedMs = nowMs();
    if (e->client && e->client->isRunning())
        return;
    evictIfNeeded(cfg.key);
    spawnClient(e);
}

void AgentPool::runTurn(const SessionConfig &cfg, const QString &prompt, int timeoutMs, int maxToolCalls,
                        std::function<void(const TurnResult &)> done)
{
    Entry *e = ensureEntry(cfg);
    Q_ASSERT(!e->busy());
    QElapsedTimer dispatchTimer;
    dispatchTimer.start();
    e->idleTimer->stop();
    e->retryTimer->stop();
    e->done = std::move(done);
    e->pendingPrompt = prompt;
    e->pendingTimeoutMs = timeoutMs;
    e->text.clear();
    e->stderrTail.clear();
    e->usage = QJsonObject();
    e->turnStartedMs = nowMs();
    e->lastUsedMs = e->turnStartedMs;
    e->firstEventMs = -1;
    e->firstTextMs = -1;
    e->toolCalls = 0;
    e->maxToolCalls = maxToolCalls;
    e->initRetriesUsed = 0;
    e->sawOutput = false;
    e->timedOut = false;
    e->stepBudgetExceeded = false;
    e->cancelRequested = false;

    const bool warmProcess = e->client && e->client->isRunning() && e->client->isInitialized();
    const bool reuseFresh = cfg.freshSession && warmProcess;
    const bool warm = reuseFresh || (e->client && e->client->isRunning() && e->client->isReady());
    e->warmAtDispatch = warm;
    appendLog(e->cfg.logPath, QStringLiteral("\n--- prompt (%1, %2) ---\n%3\n")
                                      .arg(QDateTime::currentDateTime().toString(Qt::ISODate),
                                           reuseFresh ? QStringLiteral("quente/nova-sessão")
                                                      : (warm ? QStringLiteral("quente") : QStringLiteral("fria")),
                                           prompt));
    if (reuseFresh) {
        if (cfg.mayWrite) {
            e->client->setPolicyCheck([mayWrite = cfg.mayWrite](const QString &action, const QString &target, QString *reason) {
                return action != QLatin1String("fs.write") || mayWrite(target, reason);
            });
        } else {
            e->client->setPolicyCheck({});
        }
        if (!cfg.mcpTools.isEmpty()) {
            e->client->setAcpMcpTools(cfg.mcpServerName, cfg.mcpTools);
            if (!cfg.mcpInstructions.isEmpty())
                e->client->setAcpMcpInstructions(cfg.mcpInstructions);
        }
        if (cfg.mcpServerFactory)
            e->client->setMcpServerFactory(cfg.mcpServerFactory);
        e->client->setExtraOptions(cfg.profile.options);
        e->clientReady = false;
        e->turnsInSession = 0;
        e->client->startFreshSession(cfg.profile.model, cfg.profile.effort, cfg.profile.mode, cfg.systemPrompt, cfg.logPath);
    } else if (!e->client || !e->client->isRunning()) {
        evictIfNeeded(cfg.key);
        spawnClient(e);
    }
    if (!e->busy())
        return;
    e->turnTimer->start(qMax(1000, timeoutMs));
    QJsonObject block;
    block.insert("type", "text");
    block.insert("text", prompt);
    e->client->prompt(QJsonArray{ block });
    e->dispatchUs = dispatchTimer.nsecsElapsed() / 1000;
}

void AgentPool::cancelTurn(const QString &key)
{
    Entry *e = m_entries.value(key);
    if (!e || !e->busy() || e->cancelRequested)
        return;
    e->cancelRequested = true;
    if (e->client)
        e->client->cancel();
    e->cancelGrace->start(10000);
}

void AgentPool::renewSession(const QString &key)
{
    Entry *e = m_entries.value(key);
    if (!e || e->busy())
        return;
    dropClient(e, QStringLiteral("renew"));
    e->turnsInSession = 0;
}

void AgentPool::clearIdleCallbacks()
{
    for (Entry *e : m_entries) {
        if (!e || e->busy())
            continue;
        e->cfg.mayWrite = {};
        e->cfg.mcpServerFactory = {};
        e->cfg.onToolCall = {};
        e->cfg.onChunk = {};
        e->cfg.onThought = {};
        e->cfg.onToolActivity = {};
        e->cfg.onPlanUpdated = {};
        if (e->client) {
            e->client->setPolicyCheck({});
            e->client->setMcpServerFactory({});
        }
    }
}

bool AgentPool::maybeRetryColdInit(Entry *e, const QString &reason)
{
    if (!e || !e->busy() || e->cancelRequested || e->timedOut || e->sawOutput)
        return false;
    if (e->warmAtDispatch && (!e->cfg.freshSession || e->clientReady))
        return false;
    if (e->initRetriesUsed >= m_initRetryCount)
        return false;
    if (e->clientReady && !looksLikeTransientInit(reason))
        return false;

    ++e->initRetriesUsed;
    e->turnTimer->stop();
    e->cancelGrace->stop();
    dropClient(e, QStringLiteral("init_retry"));
    appendLog(e->cfg.logPath, QStringLiteral("\n[pool] cold-start retry %1/%2: %3\n")
                                      .arg(e->initRetriesUsed).arg(m_initRetryCount).arg(reason));
    emit initRetried(e->key, e->initRetriesUsed, reason);
    e->retryTimer->start(m_initRetryBackoffMs);
    return true;
}

void AgentPool::evictPrefix(const QString &prefix)
{
    for (const QString &key : m_entries.keys()) {
        if (key.startsWith(prefix))
            evict(key);
    }
}

void AgentPool::evict(const QString &key)
{
    Entry *e = m_entries.take(key);
    if (!e)
        return;
    e->retryTimer->stop();
    if (e->busy())
        finishTurn(e, TurnResult::Kind::Cancelled, QStringLiteral("sessão removida do pool"));
    dropClient(e, QStringLiteral("evict"));
    e->turnTimer->deleteLater();
    e->cancelGrace->deleteLater();
    e->idleTimer->deleteLater();
    e->retryTimer->deleteLater();
    delete e;
}

void AgentPool::shutdownAll()
{
    const QStringList allKeys = m_entries.keys();
    for (const QString &k : allKeys)
        evict(k);
}

void AgentPool::finishTurn(Entry *e, TurnResult::Kind kind, const QString &error, const QString &stopReason)
{
    if (!e || !e->busy())
        return;
    e->turnTimer->stop();
    e->cancelGrace->stop();
    e->retryTimer->stop();
    TurnResult r;
    r.kind = kind;
    r.text = e->text.trimmed();
    r.stopReason = stopReason;
    r.error = error;
    r.durationMs = nowMs() - e->turnStartedMs;
    r.firstEventMs = e->firstEventMs;
    r.firstTextMs = e->firstTextMs;
    r.toolCalls = e->toolCalls;
    r.stepBudgetExceeded = e->stepBudgetExceeded;
    r.warm = e->warmAtDispatch;
    r.initAttempts = 1 + e->initRetriesUsed;
    r.dispatchLatencyUs = e->dispatchUs;
    r.usage = e->usage;
    r.model = e->client ? e->client->currentModel() : QString();
    if (r.model.isEmpty())
        r.model = e->cfg.profile.model;
    e->lastUsedMs = nowMs();
    appendLog(e->cfg.logPath, QStringLiteral("\n--- resposta [%1%2] ---\n%3\n")
                                      .arg(QLatin1String(TurnResult::kindName(kind)),
                                           error.isEmpty() ? QString() : QStringLiteral(": ") + error, r.text));
    if (kind == TurnResult::Kind::Ok) {
        ++e->turnsInSession;
        if (stopReason == QLatin1String("max_tokens") || stopReason == QLatin1String("max_turn_requests"))
            dropClient(e, QStringLiteral("context_full"));
        else
            armIdleTimer(e);
    } else {
        dropClient(e, QLatin1String(TurnResult::kindName(kind)));
    }
    emit turnMeasured(e->cfg.profile.id, r.metrics());
    auto done = std::move(e->done);
    e->done = nullptr;
    if (done)
        done(r);
}

} // namespace zabot::pool
