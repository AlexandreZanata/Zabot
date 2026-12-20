#include "AcpServer.h"

#include "core/goals/Sandbox.h"
#include "core/orchestrator/OrchestratorConfig.h"
#include "core/orchestrator/OrchestratorEngine.h"
#include "core/orchestrator/OrchestratorStore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSocketNotifier>
#include <QTextStream>

#include <cerrno>
#include <memory>
#include <unistd.h>

namespace zabot::ctl {

namespace {

using namespace zabot::orchestrator;

void writeJsonLine(const QJsonObject &obj)
{
    const QByteArray line = QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n';
    qsizetype sent = 0;
    while (sent < line.size()) {
        const ssize_t n = ::write(STDOUT_FILENO, line.constData() + sent, size_t(line.size() - sent));
        if (n > 0)
            sent += n;
        else if (n < 0 && errno == EINTR)
            continue;
        else
            break;
    }
}

void sendResult(const QJsonValue &id, const QJsonObject &result)
{
    writeJsonLine(QJsonObject{ { "jsonrpc", "2.0" }, { "id", id }, { "result", result } });
}

void sendError(const QJsonValue &id, int code, const QString &message)
{
    writeJsonLine(QJsonObject{ { "jsonrpc", "2.0" }, { "id", id },
                               { "error", QJsonObject{ { "code", code }, { "message", message } } } });
}

void sendUpdate(const QString &sessionId, const QJsonObject &update)
{
    writeJsonLine(QJsonObject{
        { "jsonrpc", "2.0" },
        { "method", "session/update" },
        { "params", QJsonObject{ { "sessionId", sessionId }, { "update", update } } }
    });
}

void sendChunk(const QString &sessionId, const QString &kind, const QString &text)
{
    if (text.isEmpty())
        return;
    sendUpdate(sessionId, QJsonObject{
        { "sessionUpdate", kind },
        { "content", QJsonObject{ { "type", "text" }, { "text", text } } }
    });
}

QString extractPromptText(const QJsonArray &blocks)
{
    QStringList parts;
    for (const QJsonValue &bv : blocks) {
        const QJsonObject b = bv.toObject();
        if (b.value("type").toString() == QLatin1String("text"))
            parts << b.value("text").toString();
    }
    return parts.join(QStringLiteral("\n")).trimmed();
}

struct Session {
    QString sessionId;
    QString cwd;
    bool resume = false;
    OrchestratorConfig cfg;
    OrchestratorEngine *engine = nullptr;
    QJsonValue pendingPromptId;
    bool promptActive = false;
};

} // namespace

int runAcpServer(const QString &configPath, bool acceptUnsandboxed)
{
    QHash<QString, std::shared_ptr<Session>> sessions;
    QByteArray inBuf;

    auto resolveConfig = [&](const QString &cwd, QString *err) -> std::optional<OrchestratorConfig> {
        QString candidate = configPath;
        if (candidate.isEmpty() && !cwd.isEmpty()) {
            const QString local = cwd + QStringLiteral("/.zabot/orchestrator.json");
            if (QFileInfo::exists(local))
                candidate = local;
        }
        if (!candidate.isEmpty()) {
            QStringList errs;
            auto loaded = loadOrchestratorConfig(candidate, &errs);
            if (!loaded) {
                if (err) *err = errs.join(QStringLiteral("; "));
                return std::nullopt;
            }
            return loaded;
        }
        OrchestratorConfig def = defaultOrchestratorConfig(cwd.isEmpty() ? QDir::currentPath() : cwd, QString());
        if (def.profiles.isEmpty()) {
            if (err) *err = QStringLiteral("Nenhum arquivo --config nem CLI nativo encontrado no PATH.");
            return std::nullopt;
        }
        return def;
    };

    auto handleMsg = [&](const QJsonObject &msg) {
        const QJsonValue id = msg.value("id");
        const QString method = msg.value("method").toString();
        const QJsonObject params = msg.value("params").toObject();

        if (method == QLatin1String("initialize")) {
            sendResult(id, QJsonObject{
                { "protocolVersion", 1 },
                { "agentCapabilities", QJsonObject{
                        { "loadSession", true },
                        { "promptCapabilities", QJsonObject{ { "image", false }, { "embeddedContext", true } } },
                        { "mcpCapabilities", QJsonObject{ { "http", false }, { "sse", false } } } } },
                { "agentInfo", QJsonObject{
                        { "name", "zabot-orchestrator" },
                        { "title", "Zabot (Orquestrador em Grafo)" },
                        { "version", "0.6.4" } } },
                { "authMethods", QJsonArray() }
            });
            return;
        }

        if (method == QLatin1String("session/new")) {
            const QString cwd = params.value("cwd").toString(QDir::currentPath());
            QString err;
            auto cfg = resolveConfig(cwd, &err);
            if (!cfg) {
                sendError(id, -32602, err);
                return;
            }
            if (!cfg->sandboxEnabled() && !acceptUnsandboxed) {
                sendError(id, -32003,
                          QStringLiteral("Recusado: a sessão ficaria sem sandbox. Instale o bubblewrap ou passe --accept-unsandboxed."));
                return;
            }
            auto s = std::make_shared<Session>();
            s->sessionId = OrchestratorEngine::newRunId(cfg->name);
            s->cwd = cwd;
            s->cfg = std::move(*cfg);
            sessions.insert(s->sessionId, s);
            sendResult(id, QJsonObject{ { "sessionId", s->sessionId } });
            return;
        }

        if (method == QLatin1String("session/load")) {
            const QString sid = params.value("sessionId").toString();
            const QString cwd = params.value("cwd").toString(QDir::currentPath());
            const auto saved = OrchestratorStore::loadState(runsRoot() + QLatin1Char('/') + sid);
            if (!saved) {
                sendError(id, -32602, QStringLiteral("Sessão/run %1 não encontrado.").arg(sid));
                return;
            }
            QString err;
            auto cfg = !saved->configPath.isEmpty() ? loadOrchestratorConfig(saved->configPath, nullptr) : resolveConfig(cwd, &err);
            if (!cfg) {
                sendError(id, -32602, err.isEmpty() ? QStringLiteral("Configuração do run indisponível.") : err);
                return;
            }
            auto s = std::make_shared<Session>();
            s->sessionId = sid;
            s->cwd = cwd;
            s->resume = true;
            s->cfg = std::move(*cfg);
            sessions.insert(sid, s);
            sendResult(id, QJsonObject{ { "sessionId", sid } });
            return;
        }

        if (method == QLatin1String("session/prompt")) {
            const QString sid = params.value("sessionId").toString();
            const auto s = sessions.value(sid);
            if (!s) {
                sendError(id, -32602, QStringLiteral("Sessão desconhecida: %1").arg(sid));
                return;
            }
            if (s->promptActive) {
                sendError(id, -32004, QStringLiteral("Já existe um turno em andamento nesta sessão."));
                return;
            }
            const QString text = extractPromptText(params.value("prompt").toArray());
            if (text.isEmpty()) {
                sendError(id, -32602, QStringLiteral("Prompt vazio."));
                return;
            }
            s->promptActive = true;
            s->pendingPromptId = id;
            if (s->engine) {
                s->engine->sendUserPrompt(text);
                return;
            }
            OrchestratorEngine::Options opts;
            opts.runId = s->sessionId;
            opts.resume = s->resume;
            opts.goalOverride = text;
            opts.zabotctlPath = QCoreApplication::applicationFilePath();
            auto *eng = new OrchestratorEngine(s->cfg, opts);
            s->engine = eng;
            QObject::connect(eng, &OrchestratorEngine::log, [sid](const QString &line) {
                sendChunk(sid, QStringLiteral("agent_thought_chunk"), line + QLatin1Char('\n'));
            });
            QObject::connect(eng, &OrchestratorEngine::textDelta, [sid](const QString &chunk) {
                sendChunk(sid, QStringLiteral("agent_message_chunk"), chunk);
            });
            QObject::connect(eng, &OrchestratorEngine::thoughtDelta, [sid](const QString &chunk) {
                sendChunk(sid, QStringLiteral("agent_thought_chunk"), chunk);
            });
            QObject::connect(eng, &OrchestratorEngine::planChanged, [sid](const QVariantList &entries) {
                sendUpdate(sid, QJsonObject{
                    { "sessionUpdate", "plan" },
                    { "entries", QJsonArray::fromVariantList(entries) }
                });
            });
            QObject::connect(eng, &OrchestratorEngine::toolActivity, [sid](const QString &taskId, const QString &title, const QString &st) {
                sendUpdate(sid, QJsonObject{
                    { "sessionUpdate", "tool_call" },
                    { "toolCallId", taskId.isEmpty() ? QStringLiteral("orch") : taskId },
                    { "title", taskId.isEmpty() ? title : QStringLiteral("[%1] %2").arg(taskId, title) },
                    { "status", st.isEmpty() ? QStringLiteral("in_progress") : st }
                });
            });
            QObject::connect(eng, &OrchestratorEngine::finished, [s, sid](int code) {
                s->promptActive = false;
                const QString stopReason = (code == OrchestratorEngine::ExitStopped)
                        ? QStringLiteral("cancelled")
                        : QStringLiteral("end_turn");
                sendResult(s->pendingPromptId, QJsonObject{
                    { "stopReason", stopReason },
                    { "runId", sid },
                    { "status", s->engine ? s->engine->status() : QString() }
                });
            });

            QString startErr;
            if (!eng->start(&startErr)) {
                s->promptActive = false;
                delete eng;
                s->engine = nullptr;
                sendError(id, -32603, startErr);
            }
            return;
        }

        if (method == QLatin1String("session/cancel")) {
            const QString sid = params.value("sessionId").toString();
            if (const auto s = sessions.value(sid)) {
                if (s->engine)
                    s->engine->requestStop(QStringLiteral("cancelado pelo cliente ACP"));
            }
            return;
        }

        if (msg.contains("id"))
            sendError(id, -32601, QStringLiteral("Método ACP não suportado: %1").arg(method));
    };

    QSocketNotifier stdinNot(STDIN_FILENO, QSocketNotifier::Read);
    QObject::connect(&stdinNot, &QSocketNotifier::activated, [&]() {
        char buf[8192];
        const ssize_t n = ::read(STDIN_FILENO, buf, sizeof(buf));
        if (n <= 0) {
            QCoreApplication::exit(0);
            return;
        }
        inBuf.append(buf, int(n));
        int nl = -1;
        while ((nl = inBuf.indexOf('\n')) >= 0) {
            const QByteArray line = inBuf.left(nl).trimmed();
            inBuf.remove(0, nl + 1);
            if (line.isEmpty())
                continue;
            QJsonParseError pe{};
            const QJsonDocument doc = QJsonDocument::fromJson(line, &pe);
            if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
                sendError(QJsonValue::Null, -32700, QStringLiteral("JSON inválido."));
                continue;
            }
            handleMsg(doc.object());
        }
    });

    const int rc = QCoreApplication::exec();
    for (auto &s : sessions) {
        if (s->engine) {
            s->engine->requestStop(QStringLiteral("servidor ACP encerrado"));
            delete s->engine;
            s->engine = nullptr;
        }
    }
    return rc;
}

} // namespace zabot::ctl
