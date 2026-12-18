#pragma once

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QStandardPaths>
#include <QString>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QDateTime>
#include <QUrl>

namespace zabot {

inline QString dataDir()
{
    const QByteArray env = qgetenv("ZABOT_DATA_DIR");
    QString root = env.isEmpty() ? (QDir::homePath() + "/.local/share/zabot") : QString::fromLocal8Bit(env);
    QDir().mkpath(root);
    return root;
}

inline QString botsDir() { const QString d = dataDir() + "/bots"; QDir().mkpath(d); return d; }
inline QString themesPath() { const QString d = dataDir() + "/themes"; QDir().mkpath(d); return d; }
inline QString connectorsDir() { const QString d = dataDir() + "/connectors"; QDir().mkpath(d); return d; }
inline QString dbPath() { return dataDir() + "/zabot.db"; }

inline QJsonDocument readJsonFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray raw = f.readAll();
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &err);
    return err.error == QJsonParseError::NoError ? doc : QJsonDocument();
}

inline bool writeJsonFile(const QString &path, const QJsonDocument &doc)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    const QString tmp = path + ".tmp";
    {
        QFile f(tmp);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return false;
        f.write(doc.toJson(QJsonDocument::Indented));
        f.close();
    }
    QFile::remove(path);
    return QFile::rename(tmp, path);
}

inline bool writeJsonFile(const QString &path, const QJsonObject &obj)
{
    return writeJsonFile(path, QJsonDocument(obj));
}

inline QByteArray readResource(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

inline QJsonObject toJsonObject(const QVariantMap &map) { return QJsonObject::fromVariantMap(map); }
inline QVariantMap toVariantMap(const QJsonObject &obj) { return obj.toVariantMap(); }
inline QVariantList toVariantList(const QJsonArray &arr) { return arr.toVariantList(); }
inline QJsonArray toJsonArray(const QVariantList &list) { return QJsonArray::fromVariantList(list); }

inline qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

inline QString compactNow() { return QDateTime::currentDateTime().toString("HH:mm"); }

} // namespace zabot
