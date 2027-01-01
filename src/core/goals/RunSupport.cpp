#include "RunSupport.h"
#include "../router/ModelCatalog.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <fcntl.h>
#include <unistd.h>

namespace zabot::runs {

bool validId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("\\A[A-Za-z0-9_-][A-Za-z0-9_.-]{0,127}\\z"));
    return re.match(id).hasMatch() && !id.contains("..") && !id.endsWith('.') && !id.endsWith(".lock");
}

bool writeJson(const QString &path, const QJsonObject &object)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const auto data = QJsonDocument(redactFields(object)).toJson(QJsonDocument::Compact);
    if (file.write(data) != data.size() || !file.commit())
        return false;
    const int fd = ::open(QFile::encodeName(QFileInfo(path).absolutePath()).constData(), O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    const bool ok = ::fsync(fd) == 0;
    ::close(fd);
    return ok;
}

QJsonObject readJson(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

bool append(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return !QFileInfo(path).isSymLink() && file.open(QIODevice::Append)
        && file.write(bytes) == bytes.size() && file.flush() && ::fdatasync(file.handle()) == 0;
}

QString redact(QString text)
{
    static const QRegularExpression credentials(QStringLiteral(
        R"rx((?i)\b(bearer\s+|(?:api[_-]?key|access[_-]?token|password|secret|token)["']?\s*[:=]\s*["']?)[^\s"',}]+)rx"));
    static const QRegularExpression keys(QStringLiteral(R"(\b(?:sk-|gh[pousr]_|github_pat_)[a-zA-Z0-9_-]{12,})"));
    return text.replace(credentials, QStringLiteral("\\1[redacted]")).replace(keys, QStringLiteral("[redacted]"));
}

static QJsonValue redactValue(const QJsonValue &value)
{
    if (value.isString())
        return redact(value.toString());
    if (value.isObject())
        return redactFields(value.toObject());
    if (value.isArray()) {
        QJsonArray items;
        for (const auto &item : value.toArray())
            items.append(redactValue(item));
        return items;
    }
    return value;
}

QJsonObject redactFields(const QJsonObject &object)
{
    static const QRegularExpression sensitive(QStringLiteral(
        "(?i)(?:^|[_-])(?:api[_-]?key|token|secret|password|authorization|private[_-]?key)$"));
    QJsonObject out;
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (it.value().isString() && sensitive.match(it.key()).hasMatch())
            out.insert(it.key(), QStringLiteral("[redacted]"));
        else
            out.insert(it.key(), redactValue(it.value()));
    }
    return out;
}

void appendLog(const QString &path, const QByteArray &bytes)
{
    if (path.isEmpty() || QFileInfo(path).isSymLink())
        return;
    constexpr int cap = 1024 * 1024;
    const QByteArray data = redact(QString::fromUtf8(bytes)).toUtf8().right(cap);
    QFile file(path);
    QDir().mkpath(QFileInfo(path).absolutePath());
    if (file.size() + data.size() > cap) {
        const QString previous = path + ".1";
        if (QFileInfo::exists(previous) && !QFile::remove(previous))
            return;
        if (!QFile::rename(path, previous))
            return;
    }
    if (file.open(QIODevice::Append))
        file.write(data);
}

void trimLogs(const QString &dir)
{
    // Scan only the engine-owned logs tree. Never touch worktrees, journal or evidence blobs.
    if (QFileInfo(dir).isSymLink())
        return;
    QDirIterator it(dir, {"*.log", "*.log.1"}, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    QList<QFileInfo> files;
    qint64 bytes = 0;
    while (it.hasNext()) {
        files.append(it.nextFileInfo());
        bytes += files.last().size();
    }
    constexpr qint64 cap = 64 * 1024 * 1024;
    if (bytes <= cap && files.size() <= 1024)
        return;
    std::sort(files.begin(), files.end(), [](const QFileInfo &a, const QFileInfo &b) {
        return a.lastModified() < b.lastModified();
    });
    while (!files.isEmpty() && (bytes > cap || files.size() > 1024)) {
        const auto file = files.takeFirst();
        if (QFile::remove(file.absoluteFilePath()))
            bytes -= file.size();
    }
}

QJsonObject offsets(const QString &dir, const QString &journal, qint64 nextSeq)
{
    return {{"journal_bytes", QFileInfo(dir + journal).size()},
            {"results_bytes", QFileInfo(dir + "/results.tsv").size()}, {"next_seq", nextSeq}};
}

bool recover(const QString &dir, const QString &journal, const QJsonObject &cp, qint64 *nextSeq)
{
    QFile log(dir + journal), results(dir + "/results.tsv");
    if (QFileInfo(log).isSymLink() || QFileInfo(results).isSymLink())
        return false;
    if (!cp.isEmpty()) {
        const auto j = cp.value("journal_bytes").toInteger(-1);
        const auto r = cp.value("results_bytes").toInteger(-1);
        *nextSeq = cp.value("next_seq").toInteger();
        if (j < 0 || r < 0 || j > log.size() || r > results.size() || *nextSeq < 1)
            return false;
        // A damaged committed prefix is never silently replaced.
        if (j > 0) {
            if (!log.open(QIODevice::ReadOnly))
                return false;
            qint64 start = j - 1;
            QByteArray last;
            while (start > 0) {
                const auto block = qMin<qint64>(8192, start);
                start -= block;
                if (!log.seek(start))
                    return false;
                const auto part = log.read(block);
                const auto newline = part.lastIndexOf('\n');
                last.prepend(part.mid(newline + 1));
                if (newline >= 0)
                    break;
            }
            if (QJsonDocument::fromJson(last).object().value("seq").toInteger(-1) != *nextSeq - 1
                || !log.seek(j - 1) || log.read(1) != "\n")
                return false;
        } else if (*nextSeq != 1) {
            return false;
        }
        log.close();
        return (log.size() == j || log.resize(j)) && (results.size() == r || results.resize(r));
    }
    // Compatibility with runs created before offsets were persisted.
    *nextSeq = 1;
    if (!log.exists())
        return true;
    if (!log.open(QIODevice::ReadOnly))
        return false;
    while (!log.atEnd()) {
        const auto pos = log.pos();
        const QByteArray line = log.readLine();
        if (!line.endsWith('\n')) {
            log.close();
            return log.resize(pos);
        }
        const auto seq = QJsonDocument::fromJson(line).object().value("seq").toInteger();
        if (seq < *nextSeq)
            return false;
        *nextSeq = seq + 1;
    }
    return true;
}

qint64 deadline(qint64 created, double hours)
{
    if (!(hours > 0))
        return 0;
    return created + qBound<qint64>(1, qRound64(qMin(hours, 1.0e9) * 3600000.0), 3600000000000000LL);
}

void armDeadline(QTimer &timer, qint64 end, std::function<void()> expired)
{
    if (!end)
        return;
    timer.setTimerType(Qt::PreciseTimer);
    timer.setSingleShot(true);
    auto arm = [&timer, end, expired]() {
        const auto left = end - QDateTime::currentMSecsSinceEpoch();
        if (left <= 0)
            expired();
        else
            timer.start(int(qMin<qint64>(left, 3600000)));
    };
    QObject::connect(&timer, &QTimer::timeout, &timer, arm);
    arm();
}

void heartbeat(QTimer &timer, const QString &dir)
{
    auto beat = [dir, ticks = 0]() mutable {
        if (++ticks % 60 == 0)
            trimLogs(dir + "/logs");
        writeJson(dir + "/heartbeat.json", {{"heartbeat_ms", QDateTime::currentMSecsSinceEpoch()},
                                             {"pid", int(::getpid())}});
    };
    QObject::connect(&timer, &QTimer::timeout, &timer, beat);
    beat();
    timer.start(5000);
}

QJsonObject liveStatus(const QString &dir, QJsonObject state)
{
    state.insert("heartbeat_ms", readJson(dir + "/heartbeat.json").value("heartbeat_ms"));
    const auto end = state.value("deadline_ms").toInteger();
    if (end)
        state.insert("remaining_ms", qMax<qint64>(0, end - QDateTime::currentMSecsSinceEpoch()));
    return state;
}

QJsonObject turnUsage(const QJsonObject &u, const QString &agent, const QString &model, qint64 duration, bool recovery)
{
    static const router::ModelCatalog catalog = [] {
        router::ModelCatalog c;
        if (!c.loadFromFile(router::ModelCatalog::defaultUserCatalogPath()))
            c.loadFromFile(router::ModelCatalog::bundledCatalogPath());
        return c;
    }();
    auto n = [&u](const char *key) { return qMax<qint64>(0, u.value(key).toInteger()); };
    const qint64 input = n("inputTokens"), output = n("outputTokens"), thought = n("thoughtTokens");
    const qint64 cached = n("cachedReadTokens"), written = n("cachedWriteTokens");
    const double total = n("totalTokens") ? double(n("totalTokens")) : double(input) + output + thought + cached + written;
    QJsonObject result{{"turns", 1}, {"agent_ms", duration}, {"input_tokens", input}, {"output_tokens", output},
                       {"thought_tokens", thought}, {"cached_read_tokens", cached}, {"cached_write_tokens", written},
                       {"total_tokens", total}, {"unmetered_turns", u.isEmpty() ? 1 : 0}};
    const auto cost = u.value("cost");
    const double usd = cost.isObject() && cost.toObject().value("currency").toString() == "USD"
        ? cost.toObject().value("amount").toDouble(-1) : cost.toDouble(-1);
    if (usd >= 0)
        result.insert("reported_cost_usd", usd);
    if (const auto *entry = catalog.resolve(agent, model); entry && !model.isEmpty() && u.contains("inputTokens") && u.contains("outputTokens")) {
        const auto &b = entry->billing;
        if (b.inputPer1mUsd > 0 && b.outputPer1mUsd > 0 && (!cached || b.cachePer1mUsd > 0))
            result.insert("estimated_cost_usd", ((double(input) + written) * b.inputPer1mUsd
                + (double(output) + thought) * b.outputPer1mUsd + cached * b.cachePer1mUsd) / 1e6);
    }
    if (!result.contains("estimated_cost_usd"))
        result.insert("unpriced_turns", 1);
    if (recovery) {
        const auto keys = result.keys();
        for (const auto &key : keys)
            result.insert("recovery_" + key, result.value(key));
    }
    return result;
}

void accumulate(QJsonObject &total, const QJsonObject &delta)
{
    for (auto it = delta.begin(); it != delta.end(); ++it)
        if (it.value().isDouble())
            total.insert(it.key(), total.value(it.key()).toDouble() + it.value().toDouble());
}

QJsonObject report(const QJsonObject &state, int count)
{
    const auto wall = qMax<qint64>(0, state.value("updated_at_ms").toInteger() - state.value("created_at_ms").toInteger());
    QJsonObject result{{"run_id", state.value("run_id")}, {"status", state.value("status")},
                       {"wall_ms", wall}, {"units", count}, {"mean_wall_ms", count ? double(wall) / count : 0},
                       {"deadline_ms", state.value("deadline_ms")}, {"usage", state.value("usage")}};
    for (const auto *key : {"best", "best_metric", "best_proven_metric", "total_waves", "rsi_wave", "stats"})
        result.insert(key, state.value(key));
    return result;
}
} // namespace zabot::runs
