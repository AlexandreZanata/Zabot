#pragma once

#include <QString>

#include <functional>

struct sqlite3;
struct sqlite3_stmt;

namespace zabot::store {

// Thin C-API SQLite wrapper with WAL, NFS EXCLUSIVE locking detection, FTS5, and online backup API
// (ADR-0007, INV-05, INV-11). Never used on the UI thread.
class Database
{
public:
    Database() = default;
    ~Database();

    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;

    bool open(const QString &path, bool readOnly = false, bool forceExclusive = false, QString *error = nullptr);
    void close();
    bool isOpen() const { return m_db != nullptr; }
    bool isReadOnly() const { return m_readOnly; }
    bool isExclusive() const { return m_exclusive; }
    QString path() const { return m_path; }
    sqlite3 *raw() const { return m_db; }

    bool exec(const QString &sql, QString *error = nullptr) const;
    bool beginImmediate(QString *error = nullptr) const;
    bool commit(QString *error = nullptr) const;
    bool rollback() const;

    bool checkpointPassive(int *logFrames = nullptr, int *checkpointed = nullptr) const;
    bool optimize() const;
    bool backupTo(const QString &destPath, QString *error = nullptr) const;
    static bool restoreFrom(const QString &backupPath, const QString &destPath, QString *error = nullptr);

    static bool isNetworkFilesystem(const QString &dirPath);
    QString lastError() const;

private:
    sqlite3 *m_db = nullptr;
    QString m_path;
    bool m_readOnly = false;
    bool m_exclusive = false;
};

// RAII wrapper for sqlite3_stmt.
class Statement
{
public:
    Statement() = default;
    Statement(const Database &db, const char *sql, QString *error = nullptr);
    ~Statement();

    Statement(const Statement &) = delete;
    Statement &operator=(const Statement &) = delete;

    bool valid() const { return m_stmt != nullptr; }
    sqlite3_stmt *raw() const { return m_stmt; }

    void bindText(int idx, const QString &val);
    void bindTextOrNull(int idx, const QString &val);
    void bindInt64(int idx, qint64 val);
    void bindDouble(int idx, double val);
    void bindNull(int idx);

    int step();
    void reset();

    QString colText(int idx) const;
    qint64 colInt64(int idx) const;
    double colDouble(int idx) const;
    bool colIsNull(int idx) const;

private:
    sqlite3_stmt *m_stmt = nullptr;
};

} // namespace zabot::store
