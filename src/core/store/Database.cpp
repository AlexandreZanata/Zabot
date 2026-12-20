#include "Database.h"

#include "../i18n/Translator.h"

#include <QDir>
#include <QFileInfo>

#include <sqlite3.h>
#include <sys/statfs.h>

namespace zabot::store {

namespace {

constexpr unsigned long kNfsMagic = 0x6969UL;
constexpr unsigned long kSmbMagic = 0x517BUL;
constexpr unsigned long kCifsMagic = 0xFF534D42UL;
constexpr unsigned long kSmb2Magic = 0xFE534D42UL;

} // namespace

Database::~Database()
{
    close();
}

bool Database::isNetworkFilesystem(const QString &dirPath)
{
    struct statfs st {};
    QString probe = dirPath;
    while (!probe.isEmpty() && !QFileInfo::exists(probe)) {
        const int slash = probe.lastIndexOf(QLatin1Char('/'));
        if (slash <= 0)
            break;
        probe = probe.left(slash);
    }
    if (::statfs(probe.toUtf8().constData(), &st) != 0)
        return false;
    const unsigned long t = static_cast<unsigned long>(st.f_type);
    return t == kNfsMagic || t == kSmbMagic || t == kCifsMagic || t == kSmb2Magic;
}

bool Database::open(const QString &path, bool readOnly, bool forceExclusive, QString *error)
{
    close();
    m_path = path;
    m_readOnly = readOnly;
    if (!readOnly && path != QLatin1String(":memory:"))
        QDir().mkpath(QFileInfo(path).absolutePath());

    int flags = readOnly ? SQLITE_OPEN_READONLY : (SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE);
    if (path == QLatin1String(":memory:"))
        flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
    if (path.startsWith(QLatin1String("file:")))
        flags |= SQLITE_OPEN_URI;
    flags |= SQLITE_OPEN_FULLMUTEX;

    const int rc = ::sqlite3_open_v2(path.toUtf8().constData(), &m_db, flags, nullptr);
    if (rc != SQLITE_OK) {
        const QString msg = m_db ? QString::fromUtf8(::sqlite3_errmsg(m_db)) : QStringLiteral("sqlite3_open_v2 failed");
        if (error)
            *error = i18n::tr("store.open_fail", { path, msg });
        close();
        return false;
    }

    ::sqlite3_busy_timeout(m_db, 5000);
    if (!readOnly) {
        m_exclusive = forceExclusive || (path != QLatin1String(":memory:") && isNetworkFilesystem(QFileInfo(path).absolutePath()));
        if (m_exclusive)
            exec(QStringLiteral("PRAGMA locking_mode=EXCLUSIVE;"));
        exec(QStringLiteral("PRAGMA journal_mode=WAL;"));
        exec(QStringLiteral("PRAGMA synchronous=NORMAL;"));
        exec(QStringLiteral("PRAGMA foreign_keys=ON;"));
        exec(QStringLiteral("PRAGMA temp_store=MEMORY;"));
    }
    return true;
}

void Database::close()
{
    if (m_db) {
        ::sqlite3_close_v2(m_db);
        m_db = nullptr;
    }
    m_exclusive = false;
}

bool Database::exec(const QString &sql, QString *error) const
{
    if (!m_db) {
        if (error) *error = QStringLiteral("database not open");
        return false;
    }
    char *errmsg = nullptr;
    const int rc = ::sqlite3_exec(m_db, sql.toUtf8().constData(), nullptr, nullptr, &errmsg);
    if (rc != SQLITE_OK) {
        if (error)
            *error = errmsg ? QString::fromUtf8(errmsg) : lastError();
        if (errmsg)
            ::sqlite3_free(errmsg);
        return false;
    }
    return true;
}

bool Database::beginImmediate(QString *error) const
{
    return exec(QStringLiteral("BEGIN IMMEDIATE;"), error);
}

bool Database::commit(QString *error) const
{
    return exec(QStringLiteral("COMMIT;"), error);
}

bool Database::rollback() const
{
    return exec(QStringLiteral("ROLLBACK;"));
}

bool Database::checkpointPassive(int *logFrames, int *checkpointed) const
{
    if (!m_db || m_readOnly)
        return false;
    int pnLog = 0;
    int pnCkpt = 0;
    const int rc = ::sqlite3_wal_checkpoint_v2(m_db, nullptr, SQLITE_CHECKPOINT_PASSIVE, &pnLog, &pnCkpt);
    if (logFrames) *logFrames = pnLog;
    if (checkpointed) *checkpointed = pnCkpt;
    return rc == SQLITE_OK;
}

bool Database::optimize() const
{
    if (!m_db || m_readOnly)
        return false;
    return exec(QStringLiteral("PRAGMA optimize;"));
}

bool Database::backupTo(const QString &destPath, QString *error) const
{
    if (!m_db) {
        if (error) *error = QStringLiteral("database not open");
        return false;
    }
    QDir().mkpath(QFileInfo(destPath).absolutePath());
    sqlite3 *dst = nullptr;
    if (::sqlite3_open_v2(destPath.toUtf8().constData(), &dst,
                          SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
        if (error)
            *error = i18n::tr("store.backup_fail", { dst ? QString::fromUtf8(::sqlite3_errmsg(dst)) : QStringLiteral("open failed") });
        if (dst) ::sqlite3_close_v2(dst);
        return false;
    }
    sqlite3_backup *bk = ::sqlite3_backup_init(dst, "main", m_db, "main");
    if (!bk) {
        if (error)
            *error = i18n::tr("store.backup_fail", { QString::fromUtf8(::sqlite3_errmsg(dst)) });
        ::sqlite3_close_v2(dst);
        return false;
    }
    const int rc = ::sqlite3_backup_step(bk, -1);
    const int finishRc = ::sqlite3_backup_finish(bk);
    ::sqlite3_close_v2(dst);
    if (rc != SQLITE_DONE || finishRc != SQLITE_OK) {
        if (error)
            *error = i18n::tr("store.backup_fail", { QStringLiteral("sqlite code %1/%2").arg(rc).arg(finishRc) });
        return false;
    }
    return true;
}

bool Database::restoreFrom(const QString &backupPath, const QString &destPath, QString *error)
{
    Database src;
    if (!src.open(backupPath, true, false, error))
        return false;
    return src.backupTo(destPath, error);
}

QString Database::lastError() const
{
    return m_db ? QString::fromUtf8(::sqlite3_errmsg(m_db)) : QString();
}

Statement::Statement(const Database &db, const char *sql, QString *error)
{
    if (!db.raw())
        return;
    const int rc = ::sqlite3_prepare_v2(db.raw(), sql, -1, &m_stmt, nullptr);
    if (rc != SQLITE_OK) {
        if (error) *error = db.lastError();
        if (m_stmt) {
            ::sqlite3_finalize(m_stmt);
            m_stmt = nullptr;
        }
    }
}

Statement::~Statement()
{
    if (m_stmt)
        ::sqlite3_finalize(m_stmt);
}

void Statement::bindText(int idx, const QString &val)
{
    const QByteArray u = val.toUtf8();
    ::sqlite3_bind_text(m_stmt, idx, u.constData(), int(u.size()), SQLITE_TRANSIENT);
}

void Statement::bindTextOrNull(int idx, const QString &val)
{
    if (val.isEmpty())
        bindNull(idx);
    else
        bindText(idx, val);
}

void Statement::bindInt64(int idx, qint64 val)
{
    ::sqlite3_bind_int64(m_stmt, idx, val);
}

void Statement::bindDouble(int idx, double val)
{
    ::sqlite3_bind_double(m_stmt, idx, val);
}

void Statement::bindNull(int idx)
{
    ::sqlite3_bind_null(m_stmt, idx);
}

int Statement::step()
{
    return m_stmt ? ::sqlite3_step(m_stmt) : SQLITE_MISUSE;
}

void Statement::reset()
{
    if (m_stmt) {
        ::sqlite3_reset(m_stmt);
        ::sqlite3_clear_bindings(m_stmt);
    }
}

QString Statement::colText(int idx) const
{
    const unsigned char *t = ::sqlite3_column_text(m_stmt, idx);
    const int len = ::sqlite3_column_bytes(m_stmt, idx);
    return t ? QString::fromUtf8(reinterpret_cast<const char *>(t), len) : QString();
}

qint64 Statement::colInt64(int idx) const
{
    return ::sqlite3_column_int64(m_stmt, idx);
}

double Statement::colDouble(int idx) const
{
    return ::sqlite3_column_double(m_stmt, idx);
}

bool Statement::colIsNull(int idx) const
{
    return ::sqlite3_column_type(m_stmt, idx) == SQLITE_NULL;
}

} // namespace zabot::store
