#include "MemoryClient.h"

#include "../goals/Sandbox.h"
#include "../util/Command.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryDir>
#include <QTimer>

namespace zabot::dev {

namespace {

constexpr int kRequestTimeoutMs = 30000;
constexpr int kRetryAfterMs = 10000;

qint64 now() { return QDateTime::currentMSecsSinceEpoch(); }

QString installedProgram(const QString &root)
{
    return root + QStringLiteral("/bin/ai-memory-") + MemoryClient::version();
}

// Any of the words, quoted, so that nothing typed is read as search syntax.
QString searchExpression(const QString &text)
{
    static const QRegularExpression word(QStringLiteral("[\\p{L}\\p{N}_]{2,}"));
    QStringList words;
    auto it = word.globalMatch(text);
    while (it.hasNext() && words.size() < 24)
        words << QLatin1Char('"') + it.next().captured(0) + QLatin1Char('"');
    words.removeDuplicates();
    return words.join(QStringLiteral(" OR "));
}

QString normalized(QString text) { return text.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).trimmed(); }

} // namespace

QString MemoryClient::version() { return QStringLiteral("3.7.8"); }

MemoryClient::MemoryClient(const QString &root, QObject *parent)
    : QObject(parent), m_root(root), m_process(this), m_timer(new QTimer(this))
{
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &MemoryClient::onOutput);
    connect(&m_process, &QProcess::readyReadStandardError, this, [this]() {
        const QByteArray text = m_process.readAllStandardError();
        if (!text.trimmed().isEmpty())
            m_lastError = QString::fromUtf8(text.right(400)).trimmed();
    });
    connect(&m_process, &QProcess::finished, this, [this]() {
        failAll(QStringLiteral("a memória parou (%1)").arg(m_lastError.isEmpty() ? QStringLiteral("sem mensagem") : m_lastError));
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            failAll(QStringLiteral("não foi possível iniciar a memória"));
    });
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, [this]() {
        for (const Pending &p : std::as_const(m_pending)) {
            if (p.deadlineMs <= now()) {
                m_process.kill(); // finished() answers everybody
                return;
            }
        }
        armTimer();
    });
}

MemoryClient::~MemoryClient()
{
    m_process.disconnect(this);
    stop();
}

QString MemoryClient::program() const
{
    const QString test = qEnvironmentVariable("ZABOT_TEST_MEMORY_PROGRAM");
    if (!test.isEmpty())
        return test;
    const QString own = installedProgram(m_root);
    return QFileInfo(own).isExecutable() ? own : QString();
}

void MemoryClient::stop()
{
    m_ready = false;
    if (m_process.state() == QProcess::NotRunning)
        return;
    // Closing its input is how the server is asked to finish.
    m_process.closeWriteChannel();
    if (!m_process.waitForFinished(2000)) {
        m_process.kill();
        m_process.waitForFinished(1000);
    }
}

void MemoryClient::failAll(const QString &error)
{
    m_ready = false;
    m_buffer.clear();
    m_brokenUntilMs = now() + kRetryAfterMs;
    m_lastError = error;
    const auto pending = std::exchange(m_pending, {});
    const auto waiting = std::exchange(m_waiting, {});
    for (const Pending &p : pending)
        p.reply(false, {}, error);
    for (const auto &w : waiting)
        w(); // each one sees that the memory is down and answers
}

void MemoryClient::armTimer()
{
    qint64 first = 0;
    for (const Pending &p : std::as_const(m_pending))
        first = first == 0 ? p.deadlineMs : qMin(first, p.deadlineMs);
    if (first == 0)
        m_timer->stop();
    else
        m_timer->start(int(qMax<qint64>(1, first - now())));
}

void MemoryClient::ensureStarted()
{
    if (m_process.state() != QProcess::NotRunning)
        return;
    QDir().mkpath(dataFolder());
    QDir().mkpath(m_root + QStringLiteral("/home"));
    QProcessEnvironment env;
    env.insert(QStringLiteral("HOME"), m_root + QStringLiteral("/home"));
    env.insert(QStringLiteral("PATH"), QStringLiteral("/usr/local/bin:/usr/bin:/bin"));
    env.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    env.insert(QStringLiteral("AI_MEMORY_EMBEDDING_PROVIDER"), QStringLiteral("none"));
    QString prog = program();
    QStringList args{ QStringLiteral("--data-dir"), dataFolder(), QStringLiteral("serve"), QStringLiteral("--transport"),
                      QStringLiteral("stdio"), QStringLiteral("--no-watcher"), QStringLiteral("--mcp-tool-profile"), QStringLiteral("full") };
    goals::SandboxPolicy box;
    box.enabled = goals::sandbox::available();
    box.network = false;
    box.toolchains = false;
    box.useZabotSandbox = false;
    box.readable << QFileInfo(prog).absolutePath();
    box.writable << m_root + QStringLiteral("/data") << m_root + QStringLiteral("/home");
    goals::sandbox::wrap(box, env, &prog, &args);
    m_process.setProcessEnvironment(env);
    m_process.start(prog, args);
    const QJsonObject hello{ { "protocolVersion", "2025-06-18" }, { "capabilities", QJsonObject() },
                             { "clientInfo", QJsonObject{ { "name", "zabot" }, { "version", "1" } } } };
    send(QStringLiteral("initialize"), hello, [this](bool ok, const QJsonObject &, const QString &) {
        if (!ok)
            return;
        m_process.write("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n");
        m_ready = true;
        m_brokenUntilMs = 0;
        for (const auto &w : std::exchange(m_waiting, {}))
            w();
    }, true);
}

void MemoryClient::send(const QString &method, const QJsonObject &params, Reply reply, bool raw)
{
    const int id = m_nextId++;
    m_pending.insert(id, { std::move(reply), now() + kRequestTimeoutMs, raw });
    const QJsonObject o{ { "jsonrpc", "2.0" }, { "id", id }, { "method", method }, { "params", params } };
    m_process.write(QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n');
    armTimer();
}

void MemoryClient::onOutput()
{
    m_buffer += m_process.readAllStandardOutput();
    qsizetype end = 0;
    while ((end = m_buffer.indexOf('\n')) >= 0) {
        const QJsonObject o = QJsonDocument::fromJson(m_buffer.left(end)).object();
        m_buffer.remove(0, end + 1);
        const auto it = m_pending.constFind(o.value("id").toInt());
        if (it == m_pending.constEnd())
            continue;
        const Pending p = *it;
        m_pending.erase(it);
        armTimer();
        if (o.contains("error")) {
            p.reply(false, o.value("error").toObject(), o.value("error").toObject().value("message").toString());
            continue;
        }
        const QJsonObject result = o.value("result").toObject();
        if (p.raw) {
            p.reply(true, result, {});
            continue;
        }
        const QString text = result.value("content").toArray().first().toObject().value("text").toString();
        const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8());
        const QJsonObject body = doc.isArray() ? QJsonObject{ { "items", doc.array() } } : doc.object();
        const bool failed = result.value("isError").toBool();
        p.reply(!failed, body, failed ? text : QString());
    }
}

void MemoryClient::tool(const QString &name, QJsonObject arguments, const QString &project, Reply reply)
{
    if (!installed()) {
        reply(false, {}, QStringLiteral("a memória do projeto ainda não está instalada"));
        return;
    }
    if (now() < m_brokenUntilMs && m_process.state() == QProcess::NotRunning) {
        reply(false, {}, m_lastError);
        return;
    }
    arguments.insert("workspace", QStringLiteral("zabot"));
    arguments.insert("project", project);
    ensureStarted();
    const QJsonObject params{ { "name", name }, { "arguments", arguments } };
    if (m_ready) {
        send(QStringLiteral("tools/call"), params, std::move(reply));
        return;
    }
    m_waiting.append([this, params, reply]() {
        if (m_ready)
            send(QStringLiteral("tools/call"), params, reply);
        else
            reply(false, {}, m_lastError);
    });
}

void MemoryClient::search(const QString &project, const QString &text, int limit, Reply reply)
{
    const QString words = searchExpression(text);
    if (words.isEmpty()) {
        reply(true, { { "hits", QJsonArray() } }, {});
        return;
    }
    tool(QStringLiteral("memory_query"), { { "query", words }, { "limit", limit } }, project,
         [reply](bool ok, const QJsonObject &r, const QString &error) {
        // A project without pages is not a failure.
        const bool none = !ok && error.contains(QStringLiteral("not found"), Qt::CaseInsensitive);
        reply(ok || none, none ? QJsonObject{ { "hits", QJsonArray() } } : r, none ? QString() : error);
    });
}

void MemoryClient::read(const QString &project, const QString &path, int maxChars, Reply reply)
{
    tool(QStringLiteral("memory_read_page"), { { "path", path }, { "max_chars", qBound(500, maxChars, 64000) } }, project, std::move(reply));
}

void MemoryClient::recent(const QString &project, int limit, Reply reply)
{
    tool(QStringLiteral("memory_recent"), { { "limit", limit } }, project, [reply](bool ok, const QJsonObject &r, const QString &error) {
        const bool none = !ok && error.contains(QStringLiteral("not found"), Qt::CaseInsensitive);
        QJsonArray pages;
        for (const char *key : { "pages", "items", "recent", "hits" }) {
            if (r.value(QLatin1String(key)).isArray())
                pages = r.value(QLatin1String(key)).toArray();
        }
        reply(ok || none, { { "pages", pages } }, none ? QString() : error);
    });
}

void MemoryClient::write(const QString &project, const QString &path, const QString &body, const QJsonObject &attributes, Reply reply)
{
    QJsonObject args = attributes;
    args.insert("path", path);
    args.insert("body", body);
    tool(QStringLiteral("memory_write_page"), args, project, [this, project, path, body, reply](bool ok, const QJsonObject &w, const QString &error) {
        if (!ok) {
            reply(false, w, error);
            return;
        }
        read(project, path, 64000, [path, body, reply](bool readOk, const QJsonObject &page, const QString &why) {
            const QString back = normalized(page.value("body").toString());
            const QString sent = normalized(body);
            const bool same = readOk && !back.isEmpty() && (back.contains(sent.left(60000)) || sent.contains(back));
            reply(same, { { "path", path } }, same ? QString() : readOk ? QStringLiteral("a página lida de volta é diferente da que foi gravada") : why);
        });
    });
}

void MemoryClient::remove(const QString &project, const QString &path, Reply reply)
{
    tool(QStringLiteral("memory_delete_page"), { { "path", path } }, project, std::move(reply));
}

bool MemoryClient::install(const QString &root, QString *error)
{
    if (QSysInfo::currentCpuArchitecture() != QLatin1String("x86_64")) {
        *error = QStringLiteral("a memória só está disponível para computadores x86_64");
        return false;
    }
    QDir().mkpath(root);
    const QTemporaryDir dir(root + QStringLiteral("/download-XXXXXX"));
    const QString file = dir.filePath(QStringLiteral("ai-memory.tar.gz"));
    const QString url = QStringLiteral("https://github.com/akitaonrails/ai-memory/releases/download/v%1/ai-memory-linux-x86_64.tar.gz").arg(version());
    const util::CommandResult r = util::runCommand(QStringLiteral("curl"),
                                                   { QStringLiteral("--disable"), QStringLiteral("--fail"), QStringLiteral("--silent"), QStringLiteral("--show-error"),
                                                     QStringLiteral("--location"), QStringLiteral("--proto"), QStringLiteral("=https"),
                                                     QStringLiteral("--max-filesize"), QStringLiteral("100000000"), QStringLiteral("--output"), file, url },
                                                   QString(), QProcessEnvironment::systemEnvironment(), 600000);
    if (!r.ok()) {
        *error = QStringLiteral("o download falhou: %1").arg(r.failure());
        return false;
    }
    return installFrom(root, file, error);
}

bool MemoryClient::installFrom(const QString &root, const QString &archive, QString *error)
{
    static const QByteArray expected("e15a74390bef0dacad5c80715d3d32dcdbd2c63eb864e1adb34dc148b67147c5");
    QFile f(archive);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!f.open(QIODevice::ReadOnly) || !hash.addData(&f) || hash.result().toHex() != expected) {
        *error = QStringLiteral("o arquivo não é o ai-memory %1 original (SHA-256 diferente)").arg(version());
        return false;
    }
    QDir().mkpath(root + QStringLiteral("/bin"));
    QTemporaryDir dir(root + QStringLiteral("/unpack-XXXXXX"));
    const util::CommandResult r = util::runCommand(QStringLiteral("tar"),
                                                   { QStringLiteral("-xzf"), archive, QStringLiteral("-C"), dir.path(), QStringLiteral("--no-same-owner") }, dir.path());
    QString found = dir.filePath(QStringLiteral("ai-memory"));
    if (!QFileInfo(found).isFile()) {
        for (const QFileInfo &d : QDir(dir.path()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (QFileInfo(d.absoluteFilePath() + QStringLiteral("/ai-memory")).isFile())
                found = d.absoluteFilePath() + QStringLiteral("/ai-memory");
        }
    }
    const QString target = installedProgram(root);
    if (!r.ok() || !QFileInfo(found).isFile() || (QFileInfo::exists(target) && !QFile::remove(target)) || !QFile::rename(found, target)) {
        *error = QStringLiteral("não foi possível instalar em %1").arg(target);
        return false;
    }
    return QFile::setPermissions(target, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}

} // namespace zabot::dev
