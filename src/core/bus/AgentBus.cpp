#include "AgentBus.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QUuid>

#include <algorithm>

namespace zabot::bus {

namespace {

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

} // namespace

QJsonObject Ref::toJson() const
{
    QJsonObject o;
    o.insert("type", type);
    if (!sha256.isEmpty()) o.insert("sha256", sha256);
    if (!key.isEmpty()) o.insert("key", key);
    if (!rev.isEmpty()) o.insert("rev", rev);
    if (!id.isEmpty()) o.insert("id", id);
    return o;
}

Ref Ref::fromJson(const QJsonObject &o)
{
    Ref r;
    r.type = o.value("type").toString();
    r.sha256 = o.value("sha256").toString();
    r.key = o.value("key").toString();
    r.rev = o.value("rev").toString();
    r.id = o.value("id").toString();
    return r;
}

QJsonObject Envelope::toJson() const
{
    QJsonObject o;
    o.insert("id", id);
    if (!runId.isEmpty()) o.insert("run_id", runId);
    o.insert("from", from);
    o.insert("to", to);
    o.insert("kind", kind);
    o.insert("body", body);
    if (!refs.isEmpty()) {
        QJsonArray arr;
        for (const Ref &r : refs)
            arr.append(r.toJson());
        o.insert("refs", arr);
    }
    if (!replyTo.isEmpty()) o.insert("reply_to", replyTo);
    if (priority != 0) o.insert("priority", priority);
    o.insert("created_at_ms", double(createdAtMs));
    return o;
}

QJsonObject DeliveryReceipt::toJson() const
{
    QJsonObject o;
    o.insert("id", id);
    o.insert("accepted", accepted);
    o.insert("deduplicated", deduplicated);
    o.insert("delivered", delivered);
    o.insert("warm", warm);
    o.insert("queued_position", queuedPosition);
    o.insert("latency_us", double(latencyUs));
    return o;
}

QString HandoffComposer::compose(const QString &source, const QString &target, const QString &runTitle,
                                 const QString &taskId, const QString &summary, const QString &nextStep,
                                 const QList<Ref> &refs, const QStringList &deltaLines)
{
    QString out = QStringLiteral("[handoff de %1 para %2 · run \"%3\" · tarefa %4]\n")
            .arg(source, target, runTitle, taskId);
    out += QStringLiteral("Resumo: %1\n").arg(summary.trimmed().left(1200));
    if (!nextStep.trimmed().isEmpty())
        out += QStringLiteral("Próximo passo esperado: %1\n").arg(nextStep.trimmed().left(300));
    if (!refs.isEmpty()) {
        QStringList rParts;
        for (const Ref &r : refs) {
            if (r.type == QLatin1String("blob"))
                rParts << QStringLiteral("blob sha256:%1").arg(r.sha256.left(12));
            else if (r.type == QLatin1String("board"))
                rParts << QStringLiteral("quadro:%1").arg(r.key);
            else if (r.type == QLatin1String("commit"))
                rParts << QStringLiteral("commit:%1").arg(r.rev.left(12));
            else if (r.type == QLatin1String("artifact"))
                rParts << QStringLiteral("artefato:%1").arg(r.id);
            else if (r.type == QLatin1String("task"))
                rParts << QStringLiteral("tarefa:%1").arg(r.id);
        }
        out += QStringLiteral("Referências: %1\n").arg(rParts.join(QStringLiteral(", ")));
    }
    if (!deltaLines.isEmpty())
        out += QStringLiteral("Novidades desde sua última vez:\n- %1\n").arg(deltaLines.join(QStringLiteral("\n- ")));
    return out;
}

AgentBus::AgentBus(QObject *parent) : QObject(parent) {}

void AgentBus::registerRecipient(const QString &address, bool warm, Handler handler)
{
    Recipient &r = m_recipients[address];
    r.warm = warm;
    r.handler = std::move(handler);
}

void AgentBus::setRecipientState(const QString &address, bool warm, bool busy)
{
    auto it = m_recipients.find(address);
    if (it == m_recipients.end())
        return;
    it->warm = warm;
    const bool becameIdle = it->busy && !busy;
    it->busy = busy;
    if (becameIdle)
        flushNext(address);
}

void AgentBus::unregisterRecipient(const QString &address)
{
    m_recipients.remove(address);
}

DeliveryReceipt AgentBus::send(Envelope env)
{
    QElapsedTimer timer;
    timer.start();
    DeliveryReceipt receipt;
    if (env.id.isEmpty())
        env.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (env.createdAtMs <= 0)
        env.createdAtMs = nowMs();
    if (env.kind.isEmpty())
        env.kind = QStringLiteral("inform");
    if (env.body.size() > 4096)
        env.body = env.body.left(4096);

    receipt.id = env.id;
    const QString dedupeFull = env.dedupeKey.isEmpty() ? QString() : (env.from + QLatin1Char('|') + env.to + QLatin1Char('|') + env.dedupeKey);
    if (m_seenIds.contains(env.id) || (!dedupeFull.isEmpty() && m_seenDedupe.contains(dedupeFull))) {
        receipt.accepted = true;
        receipt.deduplicated = true;
        receipt.latencyUs = timer.nsecsElapsed() / 1000;
        return receipt;
    }
    rememberSeenId(env.id);
    if (!dedupeFull.isEmpty())
        rememberSeenDedupe(dedupeFull);

    m_history.append(env);
    if (m_history.size() > 500)
        m_history.removeFirst();
    receipt.accepted = true;
    emit messageSent(env);

    auto it = m_recipients.find(env.to);
    if (it == m_recipients.end()) {
        // Recipient not registered yet: keep queued under its address so late registration can drain.
        Recipient &r = m_recipients[env.to];
        r.queue.append(env);
        receipt.queuedPosition = r.queue.size();
        receipt.latencyUs = timer.nsecsElapsed() / 1000;
        return receipt;
    }

    receipt.warm = it->warm;
    if (!it->busy && it->handler) {
        deliverNow(*it, env);
        receipt.delivered = true;
        receipt.latencyUs = timer.nsecsElapsed() / 1000;
        emit messageDelivered(env, it->warm, receipt.latencyUs);
        return receipt;
    }

    // Insert preserving priority descending, arrival FIFO within equal priority.
    int pos = it->queue.size();
    for (int i = 0; i < it->queue.size(); ++i) {
        if (env.priority > it->queue.at(i).priority) {
            pos = i;
            break;
        }
    }
    it->queue.insert(pos, env);
    receipt.queuedPosition = pos + 1;
    receipt.latencyUs = timer.nsecsElapsed() / 1000;
    return receipt;
}

void AgentBus::flushNext(const QString &address)
{
    auto it = m_recipients.find(address);
    if (it == m_recipients.end() || it->busy || !it->handler || it->queue.isEmpty())
        return;
    const Envelope env = it->queue.takeFirst();
    const qint64 latencyUs = qMax<qint64>(0, (nowMs() - env.createdAtMs) * 1000);
    deliverNow(*it, env);
    emit messageDelivered(env, it->warm, latencyUs);
}

void AgentBus::deliverNow(Recipient &r, const Envelope &env)
{
    r.busy = true;
    auto h = r.handler;
    const bool w = r.warm;
    if (h)
        h(env, w);
}

void AgentBus::rememberSeenId(const QString &id)
{
    m_seenIds.insert(id);
    m_seenIdOrder.append(id);
    while (m_seenIdOrder.size() > m_maxSeen) {
        const QString old = m_seenIdOrder.takeFirst();
        m_seenIds.remove(old);
    }
}

void AgentBus::rememberSeenDedupe(const QString &key)
{
    m_seenDedupe.insert(key);
    m_seenDedupeOrder.append(key);
    while (m_seenDedupeOrder.size() > m_maxSeen) {
        const QString old = m_seenDedupeOrder.takeFirst();
        m_seenDedupe.remove(old);
    }
}

int AgentBus::queueLength(const QString &address) const
{
    const auto it = m_recipients.constFind(address);
    return it == m_recipients.constEnd() ? 0 : it->queue.size();
}

QList<Envelope> AgentBus::recentHistory(int limit) const
{
    if (limit <= 0 || m_history.size() <= limit)
        return m_history;
    return m_history.mid(m_history.size() - limit);
}

} // namespace zabot::bus
