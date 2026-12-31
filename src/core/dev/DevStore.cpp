#include "DevStore.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QUuid>

#include <sqlite3.h>

namespace zabot::dev {

namespace {

void bindAll(store::Statement &st, const QVariantList &values)
{
    for (int i = 0; i < values.size(); ++i) {
        const QVariant &v = values.at(i);
        switch (v.typeId()) {
        case QMetaType::Bool:
        case QMetaType::Int:
        case QMetaType::UInt:
        case QMetaType::LongLong:
        case QMetaType::ULongLong:
            st.bindInt64(i + 1, v.toLongLong());
            break;
        case QMetaType::Double:
            st.bindDouble(i + 1, v.toDouble());
            break;
        case QMetaType::UnknownType:
            st.bindNull(i + 1);
            break;
        default:
            st.bindText(i + 1, v.toString());
        }
    }
}

bool runAll(store::Database &db, const QList<Sql> &statements, QString *error)
{
    for (const Sql &sql : statements) {
        store::Statement st(db, sql.text.toUtf8().constData(), error);
        if (!st.valid())
            return false;
        bindAll(st, sql.values);
        const int rc = st.step();
        if (rc != SQLITE_DONE && rc != SQLITE_ROW) {
            if (error)
                *error = db.lastError();
            return false;
        }
    }
    return true;
}

} // namespace

QJsonArray DevStore::rows(const QString &sql, const QVariantList &values) const
{
    QJsonArray out;
    if (!m_reader.isOpen() && !m_reader.open(m_writer.dbPath(), true))
        return out;
    store::Statement st(m_reader, sql.toUtf8().constData());
    if (!st.valid())
        return out;
    bindAll(st, values);
    const int columns = sqlite3_column_count(st.raw());
    while (st.step() == SQLITE_ROW) {
        QJsonObject o;
        for (int c = 0; c < columns; ++c) {
            const QString name = QString::fromUtf8(sqlite3_column_name(st.raw(), c));
            switch (sqlite3_column_type(st.raw(), c)) {
            case SQLITE_INTEGER: o.insert(name, st.colInt64(c)); break;
            case SQLITE_FLOAT: o.insert(name, st.colDouble(c)); break;
            case SQLITE_NULL: o.insert(name, QJsonValue::Null); break;
            default: o.insert(name, st.colText(c));
            }
        }
        out.append(o);
    }
    return out;
}

QJsonObject DevStore::row(const QString &sql, const QVariantList &values) const
{
    return rows(sql, values).first().toObject();
}

bool DevStore::record(const QString &type, const QString &stream, const QJsonObject &payload,
                      const QList<Sql> &statements, QString *error)
{
    store::EventInput ev;
    ev.type = type;
    ev.streamId = stream;
    ev.payload = payload;
    ev.projection = [statements](store::Database &db, const store::EventRecord &, QString *err) {
        return runAll(db, statements, err);
    };
    return m_writer.appendEventSync(std::move(ev), nullptr, error);
}

bool DevStore::write(const QList<Sql> &statements, QString *error)
{
    return m_writer.execWriteSync([statements](store::Database &db, QString *err) {
        if (!db.beginImmediate(err))
            return false;
        if (!runAll(db, statements, err) || !db.commit(err)) {
            db.rollback();
            return false;
        }
        return true;
    }, error);
}

QJsonValue DevStore::setting(const QString &key, const QJsonValue &fallback) const
{
    const QJsonObject r = row(QStringLiteral("SELECT value_json FROM dv_settings WHERE key = ?1"), { key });
    if (r.isEmpty())
        return fallback;
    return QJsonDocument::fromJson(r.value("value_json").toString().toUtf8()).object().value("v");
}

bool DevStore::setSetting(const QString &key, const QJsonValue &value)
{
    const QString json = QString::fromUtf8(QJsonDocument(QJsonObject{ { "v", value } }).toJson(QJsonDocument::Compact));
    return write({ { QStringLiteral("INSERT INTO dv_settings(key, value_json) VALUES(?1, ?2) "
                                    "ON CONFLICT(key) DO UPDATE SET value_json = excluded.value_json"), { key, json } } });
}

qint64 DevStore::nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

QString DevStore::newId(const QString &prefix)
{
    return prefix + QUuid::createUuid().toString(QUuid::Id128).left(12);
}

} // namespace zabot::dev
