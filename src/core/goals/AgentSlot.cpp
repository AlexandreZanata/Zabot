#include "AgentSlot.h"

#include "../AcpClient.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>

namespace zabot::goals {

namespace {

qint64 now() { return QDateTime::currentMSecsSinceEpoch(); }

// Variable that points to the account directory, per agent (same map used by Bots::launchFor).
QString accountEnvVar(const QString &agent)
{
    if (agent == QLatin1String("claude-code")) return QStringLiteral("CLAUDE_CONFIG_DIR");
    if (agent == QLatin1String("codex")) return QStringLiteral("CODEX_HOME");
    if (agent == QLatin1String("gemini")) return QStringLiteral("GEMINI_CLI_HOME");
    if (agent == QLatin1String("qwen")) return QStringLiteral("QWEN_HOME");
    return QString();
}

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
    m.insert("fresh_session", freshSession);
    if (stepBudgetExceeded)
        m.insert("step_budget_exceeded", true);
    if (!model.isEmpty())
        m.insert("model", model);
    static const QList<QPair<const char *, const char *>> keys{
        { "inputTokens", "input_tokens" }, { "outputTokens", "output_tokens" }, { "thoughtTokens", "thought_tokens" },
        { "cachedReadTokens", "cached_read_tokens" }, { "totalTokens", "total_tokens" } };
    for (const auto &k : keys) {
        if (usage.contains(QLatin1String(k.first)))
            m.insert(QLatin1String(k.second), usage.value(QLatin1String(k.first)).toDouble());
    }
    return m;
}

AgentSlot::AgentSlot(const AgentProfile &profile, const QString &cwd, const QString &logPath,
                     bool allowPermissions, const SandboxPolicy &sandbox, QObject *parent)
    : QObject(parent), m_profile(profile), m_cwd(cwd), m_logPath(logPath), m_allowPermissions(allowPermissions),
      m_sandbox(sandbox)
{
    m_turnTimer.setSingleShot(true);
    m_cancelGrace.setSingleShot(true);
    connect(&m_turnTimer, &QTimer::timeout, this, [this]() {
        if (!busy())
            return;
        m_timedOut = true;
        if (m_client)
            m_client->cancel();
        m_cancelGrace.start(15000);
    });
    connect(&m_cancelGrace, &QTimer::timeout, this, [this]() {
        if (!busy())
            return;
        finish(m_timedOut ? TurnResult::Kind::Timeout : TurnResult::Kind::Cancelled,
               m_stepBudgetExceeded
                       ? QStringLiteral("orçamento de passos (%1 chamadas de ferramenta) atingido").arg(m_maxToolCalls)
                       : (m_timedOut ? QStringLiteral("o agente não terminou o turno no tempo limite")
                                     : QStringLiteral("cancelado")));
    });
}

AgentSlot::~AgentSlot()
{
    m_done = nullptr;
    dropClient();
}

void AgentSlot::ensureClient()
{
    if (m_client && m_client->isRunning())
        return;
    dropClient();
    m_turnsInSession = 0;
    auto *client = new AcpClient(this);
    m_client = client;

    auto markEvent = [this]() {
        if (busy() && m_firstEventMs < 0)
            m_firstEventMs = now() - m_turnStartedMs;
    };
    connect(client, &AcpClient::chunk, this, [this, client, markEvent](const QString &t) {
        if (m_client != client)
            return;
        m_text += t;
        markEvent();
        if (busy() && m_firstTextMs < 0)
            m_firstTextMs = now() - m_turnStartedMs;
    });
    connect(client, &AcpClient::thought, this, [client, this, markEvent](const QString &) {
        if (m_client == client)
            markEvent();
    });
    connect(client, &AcpClient::toolCall, this, [this, client, markEvent](const QVariantMap &tool) {
        if (m_client != client)
            return;
        markEvent();
        ++m_toolCalls;
        appendLog(m_logPath, QStringLiteral("[ferramenta] %1 %2\n").arg(tool.value("kind").toString(), tool.value("title").toString()));
        if (busy() && m_maxToolCalls > 0 && m_toolCalls >= m_maxToolCalls && !m_timedOut) {
            m_timedOut = true;
            m_stepBudgetExceeded = true;
            client->cancel();
            m_cancelGrace.start(10000);
        }
    });
    connect(client, &AcpClient::promptUsage, this, [this, client](const QJsonObject &usage) {
        if (m_client == client)
            m_usage = usage;
    });
    connect(client, &AcpClient::configRejected, this, [this, client](const QString &id, const QString &value, const QString &message) {
        if (!busy() || m_client != client)
            return;
        finish(TurnResult::Kind::Failed, QStringLiteral("configuração \"%1\" = \"%2\" recusada: %3").arg(id, value, message));
    }, Qt::QueuedConnection);
    connect(client, &AcpClient::stderrText, this, [this](const QString &t) {
        m_stderrTail += t + QLatin1Char('\n');
        if (m_stderrTail.size() > 4000)
            m_stderrTail = m_stderrTail.right(4000);
    });
    connect(client, &AcpClient::permissionRequested, this, [this, client](qint64 id, const QVariantMap &req) {
        const QVariantList options = req.value("options").toList();
        QString chosen;
        const QStringList prefs = m_allowPermissions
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
        appendLog(m_logPath, QStringLiteral("[permissão] %1 -> %2\n")
                                 .arg(req.value("toolCall").toMap().value("title").toString(),
                                      chosen.isEmpty() ? QStringLiteral("cancelado") : chosen));
        client->replyPermission(id, chosen, chosen.isEmpty());
    });
    connect(client, &AcpClient::promptFinished, this, [this, client](const QString &stopReason) {
        if (!busy() || m_client != client)
            return;
        if (stopReason == QLatin1String("cancelled")) {
            finish(m_timedOut ? TurnResult::Kind::Timeout : TurnResult::Kind::Cancelled,
                   m_stepBudgetExceeded
                           ? QStringLiteral("orçamento de passos (%1 chamadas de ferramenta) atingido").arg(m_maxToolCalls)
                           : (m_timedOut ? QStringLiteral("tempo limite do turno") : QStringLiteral("cancelado")), stopReason);
            return;
        }
        if (stopReason == QLatin1String("refusal")) {
            finish(TurnResult::Kind::Failed, QStringLiteral("o agente recusou o pedido"), stopReason);
            return;
        }
        if (m_text.size() < 600 && looksLikeQuota(m_text)) {
            finish(TurnResult::Kind::Quota, m_text.trimmed(), stopReason);
            return;
        }
        finish(TurnResult::Kind::Ok, QString(), stopReason);
    }, Qt::QueuedConnection);
    connect(client, &AcpClient::failed, this, [this, client](const QString &message) {
        if (!busy() || m_client != client)
            return;
        const bool quota = looksLikeQuota(message) || looksLikeQuota(m_stderrTail.right(1500));
        finish(quota ? TurnResult::Kind::Quota : TurnResult::Kind::Failed, message);
    }, Qt::QueuedConnection);
    connect(client, &AcpClient::exited, this, [this, client](int code) {
        if (!busy() || m_client != client)
            return;
        const bool quota = looksLikeQuota(m_stderrTail.right(1500));
        finish(quota ? TurnResult::Kind::Quota : TurnResult::Kind::Exited,
               QStringLiteral("o processo do agente terminou (código %1)").arg(code));
    }, Qt::QueuedConnection);

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PATH"), QStringLiteral("%1/.local/bin:%2").arg(QDir::homePath(), env.value("PATH")));
    for (auto it = m_profile.env.begin(); it != m_profile.env.end(); ++it)
        env.insert(it.key(), it.value());
    const QString accVar = accountEnvVar(m_profile.agent);
    if (!m_profile.accountDir.isEmpty() && !accVar.isEmpty())
        env.insert(accVar, m_profile.accountDir);

    client->setFsRoots({ m_cwd });
    client->setStrictModel(true);
    client->connectSession(m_cwd, m_profile.model, m_profile.effort, m_profile.mode);
    QString program = m_profile.command;
    QStringList args = m_profile.args;
    if (m_sandbox.enabled) {
        SandboxPolicy pol = m_sandbox;
        pol.cwd = m_cwd;
        sandbox::wrap(pol, env, &program, &args);
    }
    appendLog(m_logPath, QStringLiteral("\n=== sessão nova: %1 (%2%3, modelo %4) em %5 ===\n")
                             .arg(m_profile.id, m_profile.command,
                                  m_sandbox.enabled ? QStringLiteral(", sandbox bwrap") : QStringLiteral(", SEM sandbox"),
                                  m_profile.model.isEmpty() ? QStringLiteral("padrão") : m_profile.model, m_cwd));
    client->start(program, args, m_cwd, env, m_logPath);
}

void AgentSlot::dropClient()
{
    if (!m_client)
        return;
    AcpClient *c = m_client;
    m_client = nullptr;
    c->disconnect(this);
    c->stopProcess();
    c->deleteLater();
}

void AgentSlot::runTurn(const QString &prompt, int timeoutMs, Done done)
{
    Q_ASSERT(!busy());
    m_done = std::move(done);
    m_text.clear();
    m_stderrTail.clear();
    m_timedOut = false;
    m_stepBudgetExceeded = false;
    m_cancelRequested = false;
    m_turnStartedMs = now();
    m_lastUsedMs = m_turnStartedMs;
    m_firstEventMs = -1;
    m_firstTextMs = -1;
    m_toolCalls = 0;
    m_usage = QJsonObject();
    m_turnFreshSession = !(m_client && m_client->isRunning());
    appendLog(m_logPath, QStringLiteral("\n--- prompt (%1) ---\n%2\n")
                             .arg(QDateTime::currentDateTime().toString(Qt::ISODate), prompt));
    ensureClient();
    if (!busy())  // start() may have failed synchronously and already finished
        return;
    m_turnTimer.start(qMax(1000, timeoutMs));
    QJsonObject block;
    block.insert("type", "text");
    block.insert("text", prompt);
    m_client->prompt(QJsonArray{ block });
}

void AgentSlot::cancelTurn()
{
    if (!busy() || m_cancelRequested)
        return;
    m_cancelRequested = true;
    if (m_client)
        m_client->cancel();
    m_cancelGrace.start(10000);
}

void AgentSlot::renewSession()
{
    if (busy())
        return;
    dropClient();
    m_turnsInSession = 0;
}

void AgentSlot::shutdown()
{
    if (busy())
        finish(TurnResult::Kind::Cancelled, QStringLiteral("encerrado"));
    dropClient();
}

void AgentSlot::finish(TurnResult::Kind kind, const QString &error, const QString &stopReason)
{
    if (!busy())
        return;
    m_turnTimer.stop();
    m_cancelGrace.stop();
    TurnResult r;
    r.kind = kind;
    r.text = m_text.trimmed();
    r.stopReason = stopReason;
    r.error = error;
    r.durationMs = now() - m_turnStartedMs;
    r.firstEventMs = m_firstEventMs;
    r.firstTextMs = m_firstTextMs;
    r.toolCalls = m_toolCalls;
    r.stepBudgetExceeded = m_stepBudgetExceeded;
    r.usage = m_usage;
    r.freshSession = m_turnFreshSession;
    r.model = m_client ? m_client->currentModel() : QString();
    if (r.model.isEmpty())
        r.model = m_profile.model;
    m_lastUsedMs = now();
    appendLog(m_logPath, QStringLiteral("\n--- resposta [%1%2] ---\n%3\n")
                             .arg(QLatin1String(TurnResult::kindName(kind)),
                                  error.isEmpty() ? QString() : QStringLiteral(": ") + error, r.text));
    if (kind == TurnResult::Kind::Ok) {
        ++m_turnsInSession;
        if (stopReason == QLatin1String("max_tokens") || stopReason == QLatin1String("max_turn_requests"))
            dropClient();  // context exhausted: the next call opens a new session
    } else {
        dropClient();      // any failure restarts from a clean session
    }
    Done done = std::move(m_done);
    m_done = nullptr;
    if (done)
        done(r);
}

bool AgentSlot::looksLikeQuota(const QString &text) const
{
    static const QRegularExpression re(
            QStringLiteral("rate.?limit|usage limit|quota|\\b429\\b|too many requests|limite de uso|"
                           "insufficient_quota|credit balance|out of credits|hit your limit"),
            QRegularExpression::CaseInsensitiveOption);
    return re.match(text).hasMatch();
}

} // namespace zabot::goals
