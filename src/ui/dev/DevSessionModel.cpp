#include "DevSessionModel.h"

#include "DevViewModel.h"

#include <QJsonArray>
#include <QPointer>

namespace zabot::ui {

DevSessionModel::DevSessionModel(QObject *parent) : QAbstractListModel(parent)
{
    if (DevViewModel *dev = DevViewModel::instance())
        connect(dev, &DevViewModel::event, this, &DevSessionModel::onEvent);
}

int DevSessionModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : count(); }

QHash<int, QByteArray> DevSessionModel::roleNames() const
{
    return { { KindRole, "kind" }, { TextRole, "text" }, { DetailsRole, "details" }, { TimeRole, "time" } };
}

QVariant DevSessionModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const Row &r = m_rows.at(index.row());
    switch (role) {
    case KindRole: return r.kind;
    case TextRole: return r.text;
    case DetailsRole: return r.details;
    case TimeRole: return r.time;
    default: return {};
    }
}

void DevSessionModel::setSessionId(const QString &id)
{
    if (id == m_id)
        return;
    beginResetModel();
    m_id = id;
    m_rows.clear();
    m_loaded = false;
    m_lastSeq = 0;
    m_stale = 0;
    m_info.clear();
    m_team.clear();
    m_approvals.clear();
    m_tasks.clear();
    m_tools.clear();
    m_thought.clear();
    endResetModel();
    emit sessionIdChanged();
    emit infoChanged();
    emit liveChanged();
    emit countChanged();
    refresh();
}

void DevSessionModel::refresh()
{
    DevViewModel *dev = DevViewModel::instance();
    if (m_id.isEmpty() || !dev || !dev->core())
        return;
    if (m_asking) {
        m_askAgain = true;
        return;
    }
    m_asking = true;
    dev->core()->call(QStringLiteral("sessions/get"), { { "session_id", m_id }, { "after_seq", m_lastSeq } },
                      [self = QPointer<DevSessionModel>(this), id = m_id](bool ok, const QJsonObject &r, int, const QString &) {
        if (!self)
            return;
        self->m_asking = false;
        if (ok && id == self->m_id)
            self->use(r);
        if (std::exchange(self->m_askAgain, false) || id != self->m_id)
            self->refresh();
    });
}

int DevSessionModel::firstLive() const
{
    int at = count();
    while (at > 0 && (m_rows.at(at - 1).kind == QLatin1String("live") || m_rows.at(at - 1).kind == QLatin1String("writing")))
        --at;
    return at;
}

void DevSessionModel::use(const QJsonObject &answer)
{
    const QJsonArray messages = answer.value("messages").toArray();
    if (!messages.isEmpty() && m_stale > 0) {
        removeRows(firstLive(), m_stale);
        m_stale = 0;
    }
    int at = firstLive();
    for (const QJsonValue &v : messages) {
        const QJsonObject m = v.toObject();
        const QString role = m.value("role").toString();
        const QVariantMap details = m.value("details").toObject().toVariantMap();
        Row row;
        row.kind = role == QLatin1String("user") ? QStringLiteral("owner")
                 : role == QLatin1String("assistant") ? QStringLiteral("agent")
                 : details.value("error").toBool() ? QStringLiteral("error") : QStringLiteral("notice");
        row.text = m.value("text").toString();
        row.details = details;
        row.time = m.value("created_at_ms").toDouble();
        insertRow(at++, row);
        m_lastSeq = m.value("seq").toDouble();
    }
    const QJsonObject live = answer.value("live").toObject();
    if (!m_loaded) { // opened in the middle of a turn
        m_tools = live.value("tools").toArray().toVariantList();
        m_thought = live.value("thought").toString();
        addText(live.value("text").toString());
        emit liveChanged();
    }
    m_loaded = true;
    m_info = answer.value("session").toObject().toVariantMap();
    m_info.insert(QStringLiteral("usage"), answer.value("usage").toArray().toVariantList());
    m_team = answer.value("team").toArray().toVariantList();
    m_approvals = answer.value("approvals").toArray().toVariantList();
    m_tasks = live.value("tasks").toArray().toVariantList();
    emit infoChanged();
}

void DevSessionModel::onEvent(const QString &type, const QString &sessionId, const QVariantMap &payload)
{
    if (type == QLatin1String("dev.team_changed") && !m_id.isEmpty()) {
        refresh();
        return;
    }
    if (sessionId != m_id || m_id.isEmpty())
        return;
    if (type == QLatin1String("dev.stream")) {
        if (!m_loaded)
            return; // the first answer brings everything up to its moment
        addText(payload.value("text").toString());
        m_thought = (m_thought + payload.value("thought").toString()).right(2000);
        for (const QVariant &v : payload.value("tools").toList()) {
            const QVariant id = v.toMap().value("id");
            const auto known = std::find_if(m_tools.begin(), m_tools.end(), [&](const QVariant &t) { return t.toMap().value("id") == id; });
            if (known != m_tools.end())
                *known = v;
            else
                m_tools.append(v);
        }
        emit liveChanged();
        return;
    }
    if (type == QLatin1String("dev.message_added") && payload.value("role").toString() == QLatin1String("assistant")) {
        // The whole answer is on its way; what arrives from now on is of the next one.
        m_stale = count() - firstLive();
        if (m_stale > 0 && m_rows.last().kind == QLatin1String("writing")) {
            m_rows.last().kind = QStringLiteral("live");
            emit dataChanged(index(count() - 1), index(count() - 1), { KindRole });
        }
        m_tools.clear();
        m_thought.clear();
        emit liveChanged();
    }
    refresh();
}

qsizetype DevSessionModel::settledLength(const QString &text)
{
    qsizetype settled = 0;
    bool code = false;
    for (qsizetype line = 0; line < text.size();) {
        const qsizetype end = text.indexOf(QLatin1Char('\n'), line);
        if (end < 0)
            break;
        const QStringView v = QStringView(text).mid(line, end - line).trimmed();
        if (v.startsWith(QLatin1String("```")) || v.startsWith(QLatin1String("~~~")))
            code = !code;
        else if (v.isEmpty() && !code && line > 0)
            settled = end + 1;
        line = end + 1;
    }
    return settled;
}

void DevSessionModel::addText(const QString &text)
{
    if (text.isEmpty())
        return;
    if (m_rows.isEmpty() || m_rows.last().kind != QLatin1String("writing"))
        insertRow(count(), { QStringLiteral("writing"), QString(), {}, 0 });
    QString whole = m_rows.last().text + text;
    const qsizetype cut = settledLength(whole);
    if (cut > 0) {
        const QString ready = whole.left(cut).trimmed();
        whole.remove(0, cut);
        if (!ready.isEmpty())
            insertRow(count() - 1, { QStringLiteral("live"), ready, {}, 0 });
    }
    m_rows.last().text = whole;
    emit dataChanged(index(count() - 1), index(count() - 1), { TextRole });
}

void DevSessionModel::insertRow(int at, const Row &row)
{
    beginInsertRows({}, at, at);
    m_rows.insert(at, row);
    endInsertRows();
    emit countChanged();
}

void DevSessionModel::removeRows(int first, int count)
{
    if (count <= 0)
        return;
    beginRemoveRows({}, first, first + count - 1);
    m_rows.remove(first, count);
    endRemoveRows();
    emit countChanged();
}

} // namespace zabot::ui
