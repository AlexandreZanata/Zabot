#pragma once

#include "../store/StoreWriter.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVariantList>

namespace zabot::dev {

struct Sql {
    QString text;
    QVariantList values;
};

// Rows and events of dev mode. Reads use a read-only connection; every write goes through StoreWriter (INV-05), and
// an event and its rows are committed together (INV-06). Lives in the core's thread.
class DevStore
{
public:
    explicit DevStore(store::StoreWriter &writer) : m_writer(writer) {}

    QJsonArray rows(const QString &sql, const QVariantList &values = {}) const;
    QJsonObject row(const QString &sql, const QVariantList &values = {}) const;

    // Appends the event and runs the statements in the same transaction.
    bool record(const QString &type, const QString &stream, const QJsonObject &payload, const QList<Sql> &statements,
                QString *error = nullptr);
    // Rows without an event of their own (messages, counters).
    bool write(const QList<Sql> &statements, QString *error = nullptr);

    QJsonValue setting(const QString &key, const QJsonValue &fallback = {}) const;
    bool setSetting(const QString &key, const QJsonValue &value);

    static qint64 nowMs();
    static QString newId(const QString &prefix);

private:
    store::StoreWriter &m_writer;
    mutable store::Database m_reader;
};

} // namespace zabot::dev
