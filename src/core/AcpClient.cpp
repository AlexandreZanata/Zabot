#include "goals/RunSupport.h"
#include <csignal>
#include <sys/prctl.h>
#include <unistd.h>
#include "AcpClient.h"
#include "Util.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QDebug>
#include <QUuid>

#include <algorithm>
#include <utility>

namespace zabot {

AcpClient::AcpClient(QObject *parent) : QObject(parent)
{
    connect(&m_proc, &QProcess::readyReadStandardOutput, this, &AcpClient::onStdout);
    connect(&m_proc, &QProcess::readyReadStandardError, this, &AcpClient::onStderr);
    connect(&m_proc, &QProcess::errorOccurred, this, &AcpClient::onError);
    connect(&m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, &AcpClient::onFinished);
}

AcpClient::~AcpClient()
{
    stopProcess();
}

void AcpClient::connectSession(const QString &cwd, const QString &model, const QString &effort,
                               const QString &mode, const QJsonArray &mcpServers,
                               const QString &systemPrompt, const QString &resumeSessionId)
{
    Q_UNUSED(cwd);
    m_requestedModel = model;
    m_requestedEffort = effort;
    m_requestedMode = mode;
    m_mcpServers = mcpServers;
    if (!m_acpTools.isEmpty()) {
        QJsonObject server;
        server.insert("type", "acp");
        server.insert("name", m_acpServerName.isEmpty() ? QStringLiteral("zabot") : m_acpServerName);
        server.insert("serverId", m_acpServerName.isEmpty() ? QStringLiteral("zabot") : m_acpServerName);
        m_mcpServers.append(server);
    }
    m_systemPrompt = systemPrompt;
    m_resumeSessionId = resumeSessionId;
    m_replaying = false;
    m_supportsSystemPrompt = false;
    m_retriedSystemPrompt = false;
    m_firstPrompt = true;
}

void AcpClient::startFreshSession(const QString &model, const QString &effort,
                                  const QString &mode, const QString &systemPrompt,
                                  const QString &logPath)
{
    if (!isRunning() || !m_initialized || m_promptActive)
        return;
    if (!logPath.isEmpty())
        m_logPath = logPath;
    m_requestedModel = model;
    m_requestedEffort = effort;
    m_requestedMode = mode;
    m_systemPrompt = systemPrompt;
    m_resumeSessionId.clear();
    m_replaying = false;
    m_ready = false;
    m_sessionId.clear();
    m_retriedSystemPrompt = false;
    m_firstPrompt = true;
    m_hasPendingPrompt = false;
    m_pendingPrompt = QJsonArray();
    m_configQueue.clear();
    m_mcpPending.clear();

    if (m_mcpServerFactory) {
        m_mcpServers = m_mcpServerFactory(m_agentCaps);
    } else if (!m_acpTools.isEmpty()) {
        m_mcpServers = QJsonArray();
        QJsonObject server;
        server.insert("type", "acp");
        server.insert("name", m_acpServerName.isEmpty() ? QStringLiteral("zabot") : m_acpServerName);
        server.insert("serverId", m_acpServerName.isEmpty() ? QStringLiteral("zabot") : m_acpServerName);
        m_mcpServers.append(server);
    }

    const bool withSp = !m_systemPrompt.isEmpty() && m_supportsSystemPrompt;
    sendNewSessionRequest(withSp);
}

void AcpClient::start(const QString &program, const QStringList &args, const QString &cwd,
                      const QProcessEnvironment &env, const QString &logPath)
{
    m_logPath = logPath;
    m_proc.setProgram(program);
    m_proc.setArguments(args);
    m_proc.setWorkingDirectory(cwd);
    m_proc.setProcessEnvironment(env);
    m_fsOwn.clear();
    for (const QString &own : { cwd, env.value("CLAUDE_CONFIG_DIR"), env.value("CODEX_HOME"), env.value("GEMINI_CLI_HOME"),
                                env.value("QWEN_HOME") }) {
        const QString canon = own.isEmpty() ? QString() : QFileInfo(own).canonicalFilePath();
        if (!canon.isEmpty())
            m_fsOwn << canon;
    }
    m_proc.setProcessChannelMode(QProcess::SeparateChannels);
    m_proc.setChildProcessModifier([parent = ::getpid()]() {
        if (::setpgid(0, 0) || ::prctl(PR_SET_PDEATHSIG, SIGKILL) || ::getppid() != parent)
            ::_exit(126);
    });
    m_proc.start();
    if (!m_proc.waitForStarted(5000)) {
        emit failed(QStringLiteral("Não foi possível iniciar o agente (%1): %2").arg(program, m_proc.errorString()));
        return;
    }
    m_nextId = 1;
    m_initialized = false;
    m_ready = false;
    m_sessionId.clear();
    m_buf.clear();

    QJsonObject caps;
    QJsonObject fs;
    fs.insert("readTextFile", true);
    fs.insert("writeTextFile", true);
    caps.insert("fs", fs);
    caps.insert("terminal", bool(m_terminalHandler));
    QJsonObject info;
    info.insert("name", "zabot");
    info.insert("title", "zabot");
    info.insert("version", "0.6.4");
    QJsonObject params;
    params.insert("protocolVersion", 1);
    params.insert("clientCapabilities", caps);
    params.insert("clientInfo", info);
    m_initId = m_nextId;
    sendRequest("initialize", params, [this](const QJsonObject &msg) {
        if (msg.contains("error")) {
            const QJsonObject e = msg.value("error").toObject();
            emit failed(e.value("message").toString(QStringLiteral("Falha ao inicializar o agente.")));
            return;
        }
        m_initialized = true;
        const QJsonObject initResult = msg.value("result").toObject();
        const QJsonObject agentCaps = initResult.value("agentCapabilities").toObject();
        m_agentCaps = agentCaps;
        const QJsonObject sessCaps = agentCaps.value("sessionCapabilities").toObject();
        m_supportsSystemPrompt = sessCaps.contains("systemPrompt") && !sessCaps.value("systemPrompt").isNull();
        m_canLoadSession = agentCaps.value("loadSession").toBool(false);
        if (m_mcpServerFactory)
            m_mcpServers = m_mcpServerFactory(agentCaps);
        emit initialized(agentCaps);
        const bool withSp = !m_systemPrompt.isEmpty() && m_supportsSystemPrompt;
        if (!m_resumeSessionId.isEmpty() && m_canLoadSession)
            sendLoadSessionRequest();
        else
            sendNewSessionRequest(withSp);
    });
}

void AcpClient::sendNewSessionRequest(bool withSystemPrompt)
{
    QJsonObject np;
    np.insert("cwd", m_proc.workingDirectory());
    np.insert("mcpServers", m_mcpServers);
    if (withSystemPrompt) {
        QJsonObject sp;
        sp.insert("mode", "append");
        QJsonArray content;
        QJsonObject tb;
        tb.insert("type", "text");
        tb.insert("text", m_systemPrompt);
        content.append(tb);
        sp.insert("content", content);
        np.insert("systemPrompt", sp);
    }
    m_newId = m_nextId;
    sendRequest("session/new", np, [this, withSystemPrompt](const QJsonObject &resp) {
        if (resp.contains("error")) {
            const QJsonObject e = resp.value("error").toObject();
            if (withSystemPrompt && !m_retriedSystemPrompt) {
                m_retriedSystemPrompt = true;
                m_supportsSystemPrompt = false;
                sendNewSessionRequest(false);
                return;
            }
            emit failed(e.value("message").toString(QStringLiteral("Falha ao criar a sessão do agente.")));
            return;
        }
        handleNewSession(resp.value("result").toObject());
    });
}

void AcpClient::sendLoadSessionRequest()
{
    QJsonObject lp;
    lp.insert("sessionId", m_resumeSessionId);
    lp.insert("cwd", m_proc.workingDirectory());
    lp.insert("mcpServers", m_mcpServers);
    if (!m_systemPrompt.isEmpty() && m_supportsSystemPrompt) {
        QJsonObject sp;
        sp.insert("mode", "append");
        QJsonArray content;
        QJsonObject tb;
        tb.insert("type", "text");
        tb.insert("text", m_systemPrompt);
        content.append(tb);
        sp.insert("content", content);
        lp.insert("systemPrompt", sp);
    }
    m_replaying = true;
    m_newId = m_nextId;
    sendRequest("session/load", lp, [this](const QJsonObject &resp) {
        m_replaying = false;
        if (resp.contains("error")) {
            // Fall back to a fresh session.
            m_resumeSessionId.clear();
            const bool withSp = !m_systemPrompt.isEmpty() && m_supportsSystemPrompt;
            sendNewSessionRequest(withSp);
            return;
        }
        QJsonObject result = resp.value("result").toObject();
        if (!result.contains("sessionId"))
            result.insert("sessionId", m_resumeSessionId);
        handleNewSession(result);
    });
}

// The values of a select may come in named groups: everybody here reads a plain list.
static QJsonArray withoutGroups(const QJsonArray &configs)
{
    QJsonArray out;
    for (const QJsonValue &v : configs) {
        QJsonObject c = v.toObject();
        QJsonArray flat;
        for (const QJsonValue &o : c.value("options").toArray()) {
            if (!o.toObject().contains("options")) {
                flat.append(o);
                continue;
            }
            for (const QJsonValue &inner : o.toObject().value("options").toArray())
                flat.append(inner);
        }
        if (c.contains("options"))
            c.insert("options", flat);
        out.append(c);
    }
    return out;
}

// Agents without a model option may list their models apart (Gemini CLI). Told as the option that the others have.
static QJsonObject modelsAsOption(const QJsonObject &models)
{
    QJsonArray values;
    for (const QJsonValue &v : models.value("availableModels").toArray()) {
        const QJsonObject m = v.toObject();
        values.append(QJsonObject{ { "value", m.value("modelId") }, { "name", m.value("name") }, { "description", m.value("description") } });
    }
    return { { "id", "model" }, { "name", "Model" }, { "category", "model" }, { "type", "select" },
             { "currentValue", models.value("currentModelId") }, { "options", values } };
}

void AcpClient::handleNewSession(const QJsonObject &result)
{
    m_sessionId = result.value("sessionId").toString();
    QJsonArray configs = withoutGroups(result.value("configOptions").toArray());
    const bool hasModel = std::any_of(configs.cbegin(), configs.cend(), [](const QJsonValue &v) {
        return v.toObject().value("id").toString() == QLatin1String("model") || v.toObject().value("category").toString() == QLatin1String("model");
    });
    const QJsonObject models = result.value("models").toObject();
    m_modelBySetModel = !hasModel && !models.value("availableModels").toArray().isEmpty();
    if (m_modelBySetModel)
        configs.append(modelsAsOption(models));
    m_configs = configs;
    m_extraQueued = false;
    emit configOptionsReady(configs.toVariantList(), result.value("modes").toObject().value("availableModes").toArray().toVariantList());
    m_configQueue.clear();
    m_currentModel.clear();
    m_modelConfigId.clear();
    for (const QJsonValue &cv : configs) {
        const QJsonObject c = cv.toObject();
        const QString id = c.value("id").toString();
        const QString category = c.value("category").toString();
        const QString current = c.value("currentValue").toString();
        const QJsonArray opts = c.value("options").toArray();
        auto hasValue = [&opts](const QString &v) {
            for (const QJsonValue &o : opts) {
                if (o.toObject().value("value").toString() == v)
                    return true;
            }
            return false;
        };
        if (id == QLatin1String("model") || category == QLatin1String("model")) {
            m_modelConfigId = id;
            m_currentModel = current;
            if (!m_requestedModel.isEmpty() && m_requestedModel != current) {
                if (hasValue(m_requestedModel)) {
                    m_configQueue.append({ id, m_requestedModel });
                } else if (m_strictModel) {
                    emit configRejected(id, m_requestedModel, QStringLiteral("o agente não oferece o modelo \"%1\"").arg(m_requestedModel));
                    return;
                }
            }
        } else if ((id == QLatin1String("mode") || category == QLatin1String("mode"))
                   && !m_requestedMode.isEmpty() && m_requestedMode != current && hasValue(m_requestedMode)) {
            m_configQueue.append({ id, m_requestedMode });
        } else if ((category == QLatin1String("thought_level") || id.contains("effort") || id.contains("thought")
                    || id.contains("reasoning"))
                   && !m_requestedEffort.isEmpty() && m_requestedEffort != current && hasValue(m_requestedEffort)) {
            m_configQueue.append({ id, m_requestedEffort });
        }
    }
    const QJsonObject modes = result.value("modes").toObject();
    const QJsonArray avail = modes.value("availableModes").toArray();
    QString modeId;
    if (!m_requestedMode.isEmpty()) {
        for (const QJsonValue &mv : avail) {
            if (mv.toObject().value("id").toString() == m_requestedMode) {
                modeId = m_requestedMode;
                break;
            }
        }
    }
    if (!modeId.isEmpty() && modes.value("currentModeId").toString() != modeId) {
        QJsonObject mp;
        mp.insert("sessionId", m_sessionId);
        mp.insert("modeId", modeId);
        sendRequest("session/set_mode", mp, [](const QJsonObject &) {});
    }
    applyNextConfig();
}

void AcpClient::setConfigOption(const QString &id, const QJsonValue &value, const ConfigReply &reply)
{
    const bool setModel = m_modelBySetModel && id == m_modelConfigId;
    const QJsonObject p = setModel ? QJsonObject{ { "sessionId", m_sessionId }, { "modelId", value } }
                                   : QJsonObject{ { "sessionId", m_sessionId }, { "configId", id }, { "value", value } };
    sendRequest(setModel ? QStringLiteral("session/set_model") : QStringLiteral("session/set_config_option"), p, [this, reply](const QJsonObject &resp) {
        const QJsonObject result = resp.value("result").toObject();
        if (result.contains("configOptions"))
            m_configs = withoutGroups(result.value("configOptions").toArray());
        reply(m_configs, resp.value("error").toObject());
    });
}

void AcpClient::applyNextConfig()
{
    if (m_configQueue.isEmpty() && !std::exchange(m_extraQueued, true)) {
        for (const QJsonValue &v : std::as_const(m_configs)) {
            const QJsonObject c = v.toObject();
            const QString wanted = m_extraOptions.value(c.value("id").toString());
            const QJsonArray values = c.value("options").toArray();
            const bool offered = std::any_of(values.cbegin(), values.cend(), [&](const QJsonValue &o) { return o.toObject().value("value").toString() == wanted; });
            if (!wanted.isEmpty() && offered && c.value("currentValue").toString() != wanted)
                m_configQueue.append({ c.value("id").toString(), wanted });
        }
    }
    if (!m_configQueue.isEmpty()) {
        const auto item = m_configQueue.takeFirst();
        setConfigOption(item.first, item.second, [this, item](const QJsonArray &newConfigs, const QJsonObject &error) {
            if (!error.isEmpty()) {
                const QString message = error.value("message").toString();
                if (item.first == m_modelConfigId && m_strictModel) {
                    emit configRejected(item.first, item.second.toString(), message);
                    return;
                }
            } else if (item.first == m_modelConfigId) {
                m_currentModel = item.second.toString();
                // Re-sync effort against the newly selected model's configOptions (ADR-0019).
                if (!newConfigs.isEmpty() && !m_requestedEffort.isEmpty() && m_requestedEffort != QLatin1String("default")) {
                    for (int i = m_configQueue.size() - 1; i >= 0; --i) {
                        const QString qid = m_configQueue.at(i).first;
                        if (qid.contains("effort") || qid.contains("thought") || qid.contains("reasoning"))
                            m_configQueue.removeAt(i);
                    }
                    for (const QJsonValue &cv : newConfigs) {
                        const QJsonObject c = cv.toObject();
                        const QString cid = c.value("id").toString();
                        const QString cat = c.value("category").toString();
                        const QString cur = c.value("currentValue").toString();
                        if (!(cat == QLatin1String("thought_level") || cid.contains("effort")
                              || cid.contains("thought") || cid.contains("reasoning"))) {
                            continue;
                        }
                        bool supported = false;
                        for (const QJsonValue &ov : c.value("options").toArray()) {
                            if (ov.toObject().value("value").toString() == m_requestedEffort) {
                                supported = true;
                                break;
                            }
                        }
                        if (supported && m_requestedEffort != cur)
                            m_configQueue.append({ cid, m_requestedEffort });
                        break;
                    }
                }
            }
            applyNextConfig();
        });
        return;
    }
    m_ready = true;
    emit sessionReady(m_sessionId);
    flushPrompt();
}

void AcpClient::prompt(const QJsonArray &blocks)
{
    m_pendingPrompt = blocks;
    m_hasPendingPrompt = true;
    if (m_ready)
        flushPrompt();
}

void AcpClient::flushPrompt()
{
    if (!m_ready || !m_hasPendingPrompt || m_promptActive || m_sessionId.isEmpty())
        return;
    m_hasPendingPrompt = false;
    m_promptActive = true;
    QJsonArray blocks = m_pendingPrompt;
    if (m_firstPrompt && !m_newSessionNote.isEmpty() && (m_resumeSessionId.isEmpty() || m_sessionId != m_resumeSessionId))
        blocks.prepend(QJsonObject{ { "type", "text" }, { "text", m_newSessionNote + QStringLiteral("\n\n---\n\n") } });
    if (m_firstPrompt && !m_supportsSystemPrompt && !m_systemPrompt.isEmpty()) {
        QJsonObject ctx;
        ctx.insert("type", "text");
        ctx.insert("text", m_systemPrompt + QStringLiteral("\n\n---\n\n"));
        blocks.prepend(ctx);
    }
    m_firstPrompt = false;
    QJsonObject p;
    p.insert("sessionId", m_sessionId);
    p.insert("prompt", blocks);
    m_promptId = m_nextId;
    sendRequest("session/prompt", p, [this](const QJsonObject &resp) {
        m_promptActive = false;
        if (resp.contains("error")) {
            const QJsonObject e = resp.value("error").toObject();
            emit failed(e.value("message").toString(QStringLiteral("O agente recusou o pedido.")));
            return;
        }
        const QJsonObject result = resp.value("result").toObject();
        if (result.value("usage").isObject())
            emit promptUsage(result.value("usage").toObject());
        emit promptFinished(result.value("stopReason").toString(QStringLiteral("end_turn")));
    });
}

void AcpClient::cancel()
{
    if (m_sessionId.isEmpty())
        return;
    QJsonObject note;
    note.insert("jsonrpc", "2.0");
    note.insert("method", "session/cancel");
    QJsonObject p;
    p.insert("sessionId", m_sessionId);
    note.insert("params", p);
    send(note);
}

void AcpClient::stopProcess()
{
    if (m_proc.state() != QProcess::NotRunning) {
        if (m_proc.processId() > 0)
            ::kill(-pid_t(m_proc.processId()), SIGKILL);
        m_proc.kill();
        m_proc.waitForFinished(1000);
    }
}

bool AcpClient::isRunning() const
{
    return m_proc.state() != QProcess::NotRunning;
}

void AcpClient::setAcpMcpTools(const QString &serverName, const QJsonArray &tools)
{
    m_acpServerName = serverName;
    m_acpTools = tools;
}

void AcpClient::setMcpServerFactory(std::function<QJsonArray(const QJsonObject &agentCaps)> factory)
{
    m_mcpServerFactory = std::move(factory);
}

void AcpClient::setPolicyCheck(PolicyCheck check)
{
    m_policyCheck = std::move(check);
}

void AcpClient::setTerminalHandler(TerminalHandler handler)
{
    m_terminalHandler = std::move(handler);
}

void AcpClient::setRedactor(std::function<QByteArray(const QByteArray &)> redactor)
{
    m_redactor = std::move(redactor);
}

void AcpClient::setFsRoots(const QStringList &roots)
{
    m_fsRoots.clear();
    for (const QString &r : roots) {
        const QString canon = QFileInfo(r).canonicalFilePath();
        m_fsRoots << (canon.isEmpty() ? QDir::cleanPath(QFileInfo(r).absoluteFilePath()) : canon);
    }
}

static bool isUnder(const QString &path, const QString &root)
{
    return path == root || path.startsWith(root + QLatin1Char('/'));
}

bool AcpClient::fsAllowed(const QString &path) const
{
    if (!QFileInfo(path).isAbsolute())
        return false;
    // Resolve links through the nearest existing ancestor (the file may not exist yet).
    QString probe = QDir::cleanPath(path);
    QString suffix;
    while (!probe.isEmpty() && !QFileInfo::exists(probe)) {
        const int slash = probe.lastIndexOf('/');
        if (slash <= 0)
            return false;
        suffix = probe.mid(slash) + suffix;
        probe = probe.left(slash);
    }
    const QString canon = QFileInfo(probe).canonicalFilePath();
    if (canon.isEmpty())
        return false;
    const QString resolved = QDir::cleanPath(canon + suffix);
    if (m_fsRoots.isEmpty()) {
        // No roots: the agent works anywhere the user does, except in zabot's own data (connector secrets and access,
        // approval settings, other agents' folders). Serving those would let it skip the connector gate (ADR-0021).
        for (const QString &folder : { dataDir(), coreDataDir(), oldDataDir() }) {
            const QString data = QFileInfo(folder).canonicalFilePath();
            if (data.isEmpty() || !isUnder(resolved, data))
                continue;
            return std::any_of(m_fsOwn.cbegin(), m_fsOwn.cend(), [&](const QString &own) {
                return own != data && isUnder(own, data) && isUnder(resolved, own);
            });
        }
        return true;
    }
    for (const QString &root : m_fsRoots) {
        if (isUnder(resolved, root))
            return true;
    }
    return false;
}

void AcpClient::completeMcpToolCall(const QString &token, bool ok, const QString &text,
                                    const QByteArray &imagePng)
{
    completeMcpToolCall(token, ok, text, QJsonObject(), imagePng);
}

void AcpClient::completeMcpToolCall(const QString &token, bool ok, const QString &text,
                                    const QJsonObject &structuredContent, const QByteArray &imagePng)
{
    if (!m_mcpPending.contains(token))
        return;
    const QJsonValue outerId = m_mcpPending.take(token);
    QJsonArray content;
    if (!text.isEmpty() || imagePng.isEmpty()) {
        QJsonObject block;
        block.insert("type", "text");
        block.insert("text", text);
        content.append(block);
    }
    if (!imagePng.isEmpty()) {
        QJsonObject block;
        block.insert("type", "image");
        block.insert("data", QString::fromLatin1(imagePng.toBase64()));
        block.insert("mimeType", "image/png");
        content.append(block);
    }
    QJsonObject serverInfo;
    serverInfo.insert("name", "zabot");
    serverInfo.insert("version", "0.6.4");
    QJsonObject meta;
    meta.insert("io.modelcontextprotocol/serverInfo", serverInfo);
    QJsonObject result;
    result.insert("resultType", "complete");
    result.insert("content", content);
    if (!structuredContent.isEmpty())
        result.insert("structuredContent", structuredContent);
    result.insert("isError", !ok);
    result.insert("_meta", meta);
    QJsonObject carrier;
    carrier.insert("result", result);
    sendResult(outerId, carrier);
}

void AcpClient::handleMcpMessage(const QJsonValue &outerId, const QJsonObject &params)
{
    const QString method = params.value("method").toString();
    const QJsonObject inner = params.value("params").toObject();
    QJsonObject serverInfo;
    serverInfo.insert("name", "zabot");
    serverInfo.insert("version", "0.6.4");
    QJsonObject meta;
    meta.insert("io.modelcontextprotocol/serverInfo", serverInfo);

    auto sendInner = [this, outerId](const QJsonObject &result) {
        QJsonObject carrier;
        carrier.insert("result", result);
        sendResult(outerId, carrier);
    };
    auto sendInnerError = [this, outerId](int code, const QString &message) {
        QJsonObject err;
        err.insert("code", code);
        err.insert("message", message);
        QJsonObject carrier;
        carrier.insert("error", err);
        sendResult(outerId, carrier);
    };

    if (method == QLatin1String("server/discover")) {
        QJsonObject result;
        result.insert("resultType", "complete");
        result.insert("supportedVersions", QJsonArray{ QStringLiteral("2026-07-28") });
        QJsonObject caps;
        caps.insert("tools", QJsonObject());
        result.insert("capabilities", caps);
        result.insert("instructions", m_acpInstructions.isEmpty()
                ? QStringLiteral("Ferramentas do zabot.")
                : m_acpInstructions);
        result.insert("_meta", meta);
        result.insert("ttlMs", 3600000);
        result.insert("cacheScope", "private");
        sendInner(result);
        return;
    }
    if (method == QLatin1String("tools/list")) {
        QJsonObject result;
        result.insert("resultType", "complete");
        result.insert("tools", m_acpTools);
        result.insert("_meta", meta);
        result.insert("ttlMs", 300000);
        result.insert("cacheScope", "private");
        sendInner(result);
        return;
    }
    if (method == QLatin1String("tools/call")) {
        const QString name = inner.value("name").toString();
        const QJsonObject args = inner.value("arguments").toObject();
        bool known = false;
        for (const QJsonValue &tv : m_acpTools) {
            if (tv.toObject().value("name").toString() == name) {
                known = true;
                break;
            }
        }
        if (!known) {
            sendInnerError(-32602, QStringLiteral("Ferramenta desconhecida: %1").arg(name));
            return;
        }
        const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);
        m_mcpPending.insert(token, outerId);
        emit mcpToolCall(token, name, args);
        return;
    }
    sendInnerError(-32601, QStringLiteral("Método não suportado: %1").arg(method));
}

void AcpClient::replyPermission(qint64 requestId, const QString &optionId, bool cancelled)
{
    QJsonObject outcome;
    if (cancelled) {
        outcome.insert("outcome", "cancelled");
    } else {
        outcome.insert("outcome", "selected");
        outcome.insert("optionId", optionId);
    }
    QJsonObject result;
    result.insert("outcome", outcome);
    sendResult(QJsonValue(double(requestId)), result);
}

void AcpClient::send(const QJsonObject &obj)
{
    if (m_proc.state() == QProcess::NotRunning)
        return;
    m_proc.write(QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n');
}

void AcpClient::sendRequest(const QString &method, const QJsonObject &params,
                            std::function<void(const QJsonObject &)> callback)
{
    const qint64 id = m_nextId++;
    if (callback)
        m_callbacks.insert(id, callback);
    QJsonObject o;
    o.insert("jsonrpc", "2.0");
    o.insert("id", double(id));
    o.insert("method", method);
    o.insert("params", params);
    send(o);
}

void AcpClient::sendResult(const QJsonValue &id, const QJsonObject &result)
{
    QJsonObject o;
    o.insert("jsonrpc", "2.0");
    o.insert("id", id);
    o.insert("result", result);
    send(o);
}

void AcpClient::sendError(const QJsonValue &id, int code, const QString &message)
{
    QJsonObject err;
    err.insert("code", code);
    err.insert("message", message);
    QJsonObject o;
    o.insert("jsonrpc", "2.0");
    o.insert("id", id);
    o.insert("error", err);
    send(o);
}

void AcpClient::onStdout()
{
    m_buf += m_proc.readAllStandardOutput();
    int nl;
    while ((nl = m_buf.indexOf('\n')) >= 0) {
        QByteArray line = m_buf.left(nl).trimmed();
        m_buf.remove(0, nl + 1);
        if (line.isEmpty())
            continue;
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(line, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            emit stderrText(QString::fromUtf8(line.left(400)));
            continue;
        }
        handleMessage(doc.object());
    }
}

void AcpClient::onStderr()
{
    m_errBuf += m_proc.readAllStandardError();
    if (m_errBuf.size() > 1024 * 1024)
        m_errBuf = m_errBuf.right(1024 * 1024);
    int nl;
    while ((nl = m_errBuf.indexOf('\n')) >= 0) {
        const QByteArray rawLine = m_errBuf.left(nl);
        const QByteArray line = m_redactor ? m_redactor(rawLine) : rawLine;
        m_errBuf.remove(0, nl + 1);
        zabot::runs::appendLog(m_logPath, line + '\n');
        emit stderrText(QString::fromUtf8(line.left(400)));
    }
}

void AcpClient::onError(QProcess::ProcessError error)
{
    if (error == QProcess::FailedToStart)
        emit failed(QStringLiteral("Falha ao iniciar o processo do agente: %1").arg(m_proc.errorString()));
}

void AcpClient::onFinished(int exitCode, QProcess::ExitStatus status)
{
    Q_UNUSED(status);
    m_ready = false;
    if (m_promptActive) {
        m_promptActive = false;
        emit failed(QStringLiteral("O agente encerrou inesperadamente (código %1).").arg(exitCode));
    }
    emit exited(exitCode);
}

void AcpClient::handleMessage(const QJsonObject &msg)
{
    if (msg.contains("method") && msg.contains("id")) {
        handleRequest(msg);
        return;
    }
    if (msg.contains("method")) {
        handleNotification(msg);
        return;
    }
    if (msg.contains("id")) {
        const qint64 id = qint64(msg.value("id").toDouble());
        if (m_callbacks.contains(id)) {
            auto cb = m_callbacks.take(id);
            cb(msg);
        }
    }
}

void AcpClient::handleRequest(const QJsonObject &msg)
{
    const QJsonValue id = msg.value("id");
    const QString method = msg.value("method").toString();
    const QJsonObject params = msg.value("params").toObject();

    if (method == QLatin1String("session/request_permission")) {
        emit permissionRequested(qint64(id.toDouble()), params.toVariantMap());
        return;
    }
    if (method == QLatin1String("mcp/message")) {
        handleMcpMessage(id, params);
        return;
    }
    if (method == QLatin1String("fs/read_text_file")) {
        const QString path = params.value("path").toString();
        if (!fsAllowed(path)) {
            sendError(id, -32603, QStringLiteral("Acesso negado fora do diretório de trabalho: %1").arg(path));
            return;
        }
        if (m_policyCheck) {
            QString reason;
            if (!m_policyCheck(QStringLiteral("fs.read"), path, &reason)) {
                sendError(id, -32003, reason.isEmpty() ? QStringLiteral("Leitura negada pela política: %1").arg(path) : reason);
                return;
            }
        }
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            sendError(id, -32603, QStringLiteral("Não foi possível ler o arquivo: %1").arg(path));
            return;
        }
        QString content = QString::fromUtf8(f.readAll());
        if (params.contains("line") || params.contains("limit")) {
            const QStringList lines = content.split('\n');
            const int start = qMax(0, params.value("line").toInt(1) - 1);
            const int count = params.contains("limit") ? params.value("limit").toInt() : lines.size() - start;
            content = lines.mid(start, count).join('\n');
        }
        QJsonObject result;
        result.insert("content", content);
        sendResult(id, result);
        return;
    }
    if (method == QLatin1String("fs/write_text_file")) {
        const QString path = params.value("path").toString();
        if (!fsAllowed(path)) {
            sendError(id, -32603, QStringLiteral("Escrita negada fora do diretório de trabalho: %1").arg(path));
            return;
        }
        if (m_policyCheck) {
            QString reason;
            if (!m_policyCheck(QStringLiteral("fs.write"), path, &reason)) {
                sendError(id, -32003, reason.isEmpty() ? QStringLiteral("Escrita negada pela política: %1").arg(path) : reason);
                return;
            }
        }
        const QString content = params.value("content").toString();
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            sendError(id, -32603, QStringLiteral("Não foi possível gravar o arquivo: %1").arg(path));
            return;
        }
        f.write(content.toUtf8());
        f.close();
        sendResult(id, QJsonObject());
        return;
    }
    if (method.startsWith(QLatin1String("terminal/")) && m_terminalHandler) {
        m_terminalHandler(method, params, [this, id](bool ok, const QJsonObject &res, const QString &err) {
            if (ok)
                sendResult(id, res);
            else
                sendError(id, -32003, err);
        });
        return;
    }
    sendError(id, -32601, QStringLiteral("Método não suportado: %1").arg(method));
}

void AcpClient::handleNotification(const QJsonObject &msg)
{
    const QString method = msg.value("method").toString();
    if (method != QLatin1String("session/update"))
        return;
    const QJsonObject params = msg.value("params").toObject();
    const QJsonObject update = params.value("update").toObject();
    const QString kind = update.value("sessionUpdate").toString();

    if (m_replaying)
        return;
    if (kind == QLatin1String("agent_message_chunk")) {
        const QJsonObject content = update.value("content").toObject();
        if (content.value("type").toString() == QLatin1String("text"))
            emit chunk(content.value("text").toString());
        return;
    }
    if (kind == QLatin1String("agent_thought_chunk")) {
        const QJsonObject content = update.value("content").toObject();
        if (content.value("type").toString() == QLatin1String("text"))
            emit thought(content.value("text").toString());
        return;
    }
    if (kind == QLatin1String("tool_call")) {
        QVariantMap tool;
        tool.insert("id", update.value("toolCallId").toString());
        tool.insert("title", update.value("title").toString());
        tool.insert("name", update.value("name").toString());
        tool.insert("kind", update.value("kind").toString());
        tool.insert("status", update.value("status").toString(QStringLiteral("pending")));
        tool.insert("rawInput", update.value("rawInput").toVariant());
        tool.insert("content", update.value("content").toVariant());
        emit toolCall(tool);
        return;
    }
    if (kind == QLatin1String("tool_call_update")) {
        QVariantMap tool;
        tool.insert("id", update.value("toolCallId").toString());
        for (const QString &k : { "title", "name", "kind", "status" }) {
            if (update.contains(k))
                tool.insert(k, update.value(k).toVariant());
        }
        if (update.contains("rawInput"))
            tool.insert("rawInput", update.value("rawInput").toVariant());
        if (update.contains("rawOutput"))
            tool.insert("rawOutput", update.value("rawOutput").toVariant());
        if (update.contains("content"))
            tool.insert("content", update.value("content").toVariant());
        emit toolUpdate(tool);
        return;
    }
    if (kind == QLatin1String("plan")) {
        emit planUpdated(update.value("entries").toArray().toVariantList());
        return;
    }
}

} // namespace zabot
