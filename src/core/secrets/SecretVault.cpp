#include "SecretVault.h"

#include "../i18n/Translator.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <sys/stat.h>

namespace zabot::secrets {

namespace {

QString sanitizeKey(const QString &name)
{
    return QString::fromLatin1(QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256).toHex());
}

void tightenDir(const QString &path)
{
    QDir().mkpath(path);
    ::chmod(path.toUtf8().constData(), 0700);
}

void tightenFile(const QString &path)
{
    ::chmod(path.toUtf8().constData(), 0600);
}

} // namespace

Redactor &Redactor::instance()
{
    static Redactor r;
    return r;
}

void Redactor::registerSecret(const QString &value)
{
    if (value.size() < 6)
        return;
    QMutexLocker lock(&m_mutex);
    if (!m_literals.contains(value)) {
        m_literals.append(value);
        // Replace longest literals first to avoid partial leaks.
        std::sort(m_literals.begin(), m_literals.end(), [](const QString &a, const QString &b) {
            return a.size() > b.size();
        });
        if (m_literals.size() > 512)
            m_literals.removeLast();
    }
}

void Redactor::clearSecrets()
{
    QMutexLocker lock(&m_mutex);
    m_literals.clear();
}

QString Redactor::redact(const QString &input) const
{
    if (input.isEmpty())
        return input;
    QString out = input;
    {
        QMutexLocker lock(&m_mutex);
        for (const QString &lit : m_literals)
            out.replace(lit, QStringLiteral("[REDACTED]"));
    }
    static const QList<QRegularExpression> kPatterns{
        QRegularExpression(QStringLiteral(R"(\bsk-(?:ant-)?[A-Za-z0-9_-]{20,}\b)")),
        QRegularExpression(QStringLiteral(R"(\b(?:ghp|gho|ghu|ghs|github_pat)_[A-Za-z0-9_]{20,}\b)")),
        QRegularExpression(QStringLiteral(R"(\bAKIA[0-9A-Z]{16}\b)")),
        QRegularExpression(QStringLiteral(R"((?i)\b(bearer\s+)[A-Za-z0-9._~+/=-]{20,})")),
        QRegularExpression(QStringLiteral(R"((?i)((?:api[_-]?key|token|secret|password)\s*[:=]\s*["']?)[^\s"',;]{12,})")),
    };
    out.replace(kPatterns.at(0), QStringLiteral("[REDACTED]"));
    out.replace(kPatterns.at(1), QStringLiteral("[REDACTED]"));
    out.replace(kPatterns.at(2), QStringLiteral("[REDACTED]"));
    out.replace(kPatterns.at(3), QStringLiteral("\\1[REDACTED]"));
    out.replace(kPatterns.at(4), QStringLiteral("\\1[REDACTED]"));
    return out;
}

QByteArray Redactor::redactBytes(const QByteArray &input) const
{
    return redact(QString::fromUtf8(input)).toUtf8();
}

SecretVault::SecretVault(const QString &dataDir, VaultBackend preferred)
    : m_dataDir(dataDir), m_vaultDir(dataDir + QStringLiteral("/vault"))
{
    tightenDir(m_vaultDir);
    m_available = detectBackend(preferred);
}

QString SecretVault::backendName() const
{
    switch (m_backend) {
    case VaultBackend::SecretService: return QStringLiteral("secret-service");
    case VaultBackend::SystemdCreds: return QStringLiteral("systemd-creds");
    case VaultBackend::PlaintextFile: return QStringLiteral("file-0600-optin");
    case VaultBackend::Auto: return QStringLiteral("none");
    }
    return QStringLiteral("none");
}

bool SecretVault::runTool(const QString &program, const QStringList &args, const QByteArray &stdinData,
                          QByteArray *stdoutData, QString *error) const
{
    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.start(program, args);
    if (!p.waitForStarted(3000)) {
        if (error) *error = p.errorString();
        return false;
    }
    if (!stdinData.isEmpty())
        p.write(stdinData);
    p.closeWriteChannel();
    if (!p.waitForFinished(5000)) {
        p.kill();
        if (error) *error = QStringLiteral("timeout");
        return false;
    }
    if (stdoutData)
        *stdoutData = p.readAllStandardOutput();
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        if (error) *error = QString::fromUtf8(p.readAllStandardError()).trimmed();
        return false;
    }
    return true;
}

bool SecretVault::detectBackend(VaultBackend preferred)
{
    auto trySecretService = [this]() {
        const QString tool = QStandardPaths::findExecutable(QStringLiteral("secret-tool"));
        if (tool.isEmpty() || qEnvironmentVariableIsEmpty("DBUS_SESSION_BUS_ADDRESS"))
            return false;
        m_backend = VaultBackend::SecretService;
        return true;
    };
    auto trySystemdCreds = [this]() {
        const QString tool = QStandardPaths::findExecutable(QStringLiteral("systemd-creds"));
        if (tool.isEmpty())
            return false;
        QByteArray enc;
        // Probe actual encrypt capability (some unprivileged containers lack credential secret key).
        if (!runTool(tool, { QStringLiteral("encrypt"), QStringLiteral("--user"), QStringLiteral("--name=probe"),
                             QStringLiteral("-"), QStringLiteral("-") },
                     QByteArray("probe"), &enc, nullptr) || enc.isEmpty()) {
            return false;
        }
        m_backend = VaultBackend::SystemdCreds;
        return true;
    };
    auto tryPlaintext = [this](bool force) {
        if (!force && qEnvironmentVariable("ZABOT_ALLOW_PLAINTEXT_VAULT") != QLatin1String("1"))
            return false;
        m_backend = VaultBackend::PlaintextFile;
        return true;
    };

    if (preferred == VaultBackend::SecretService)
        return trySecretService();
    if (preferred == VaultBackend::SystemdCreds)
        return trySystemdCreds();
    if (preferred == VaultBackend::PlaintextFile)
        return tryPlaintext(true);
    return trySecretService() || trySystemdCreds() || tryPlaintext(false);
}

QString SecretVault::credPath(const QString &name) const
{
    return m_vaultDir + QLatin1Char('/') + sanitizeKey(name) + QStringLiteral(".cred");
}

QString SecretVault::plaintextPath() const
{
    return m_vaultDir + QStringLiteral("/secrets-optin.json");
}

QString SecretVault::indexPath() const
{
    return m_vaultDir + QStringLiteral("/index.json");
}

void SecretVault::recordKey(const QString &name) const
{
    QJsonArray arr;
    QFile f(indexPath());
    if (f.open(QIODevice::ReadOnly))
        arr = QJsonDocument::fromJson(f.readAll()).array();
    if (!arr.contains(name)) {
        arr.append(name);
        QSaveFile sf(indexPath());
        if (sf.open(QIODevice::WriteOnly)) {
            sf.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
            sf.commit();
            tightenFile(indexPath());
        }
    }
}

void SecretVault::dropKey(const QString &name) const
{
    QFile f(indexPath());
    if (!f.open(QIODevice::ReadOnly))
        return;
    const QJsonArray old = QJsonDocument::fromJson(f.readAll()).array();
    QJsonArray out;
    for (const QJsonValue &v : old) {
        if (v.toString() != name)
            out.append(v);
    }
    QSaveFile sf(indexPath());
    if (sf.open(QIODevice::WriteOnly)) {
        sf.write(QJsonDocument(out).toJson(QJsonDocument::Compact));
        sf.commit();
        tightenFile(indexPath());
    }
}

QStringList SecretVault::listKeys() const
{
    QStringList out;
    QFile f(indexPath());
    if (f.open(QIODevice::ReadOnly)) {
        for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array())
            out << v.toString();
    }
    return out;
}

bool SecretVault::put(const QString &name, const QString &value, QString *error)
{
    if (!m_available) {
        if (error) *error = i18n::tr("secret.backend_unavail");
        return false;
    }
    Redactor::instance().registerSecret(value);
    if (m_backend == VaultBackend::SecretService) {
        const bool ok = runTool(QStringLiteral("secret-tool"),
                                { QStringLiteral("store"), QStringLiteral("--label=Zabot ") + name,
                                  QStringLiteral("service"), QStringLiteral("io.github.alexandrezanata.Zabot"),
                                  QStringLiteral("key"), name },
                                value.toUtf8(), nullptr, error);
        if (ok) recordKey(name);
        return ok;
    }
    if (m_backend == VaultBackend::SystemdCreds) {
        QByteArray enc;
        const QString credName = QStringLiteral("zabot-") + sanitizeKey(name).left(16);
        if (!runTool(QStringLiteral("systemd-creds"),
                     { QStringLiteral("encrypt"), QStringLiteral("--user"),
                       QStringLiteral("--name=") + credName, QStringLiteral("-"), QStringLiteral("-") },
                     value.toUtf8(), &enc, error)) {
            return false;
        }
        QSaveFile sf(credPath(name));
        if (!sf.open(QIODevice::WriteOnly)) {
            if (error) *error = sf.errorString();
            return false;
        }
        sf.write(enc);
        if (!sf.commit())
            return false;
        tightenFile(credPath(name));
        recordKey(name);
        return true;
    }
    // Explicit opt-in 0600 file.
    QJsonObject obj;
    QFile rf(plaintextPath());
    if (rf.open(QIODevice::ReadOnly))
        obj = QJsonDocument::fromJson(rf.readAll()).object();
    obj.insert(name, value);
    QSaveFile sf(plaintextPath());
    if (!sf.open(QIODevice::WriteOnly)) {
        if (error) *error = sf.errorString();
        return false;
    }
    sf.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    if (!sf.commit())
        return false;
    tightenFile(plaintextPath());
    recordKey(name);
    return true;
}

std::optional<QString> SecretVault::get(const QString &name, QString *error) const
{
    if (!m_available) {
        if (error) *error = i18n::tr("secret.backend_unavail");
        return std::nullopt;
    }
    if (m_backend == VaultBackend::SecretService) {
        QByteArray out;
        if (!runTool(QStringLiteral("secret-tool"),
                     { QStringLiteral("lookup"),
                       QStringLiteral("service"), QStringLiteral("io.github.alexandrezanata.Zabot"),
                       QStringLiteral("key"), name },
                     QByteArray(), &out, error)) {
            return std::nullopt;
        }
        const QString val = QString::fromUtf8(out);
        if (!val.isEmpty())
            Redactor::instance().registerSecret(val);
        return val;
    }
    if (m_backend == VaultBackend::SystemdCreds) {
        QFile f(credPath(name));
        if (!f.open(QIODevice::ReadOnly)) {
            if (error) *error = i18n::tr("secret.not_found", { name });
            return std::nullopt;
        }
        QByteArray out;
        const QString credName = QStringLiteral("zabot-") + sanitizeKey(name).left(16);
        if (!runTool(QStringLiteral("systemd-creds"),
                     { QStringLiteral("decrypt"), QStringLiteral("--user"),
                       QStringLiteral("--name=") + credName, QStringLiteral("-"), QStringLiteral("-") },
                     f.readAll(), &out, error)) {
            return std::nullopt;
        }
        const QString val = QString::fromUtf8(out);
        Redactor::instance().registerSecret(val);
        return val;
    }
    QFile f(plaintextPath());
    if (!f.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
    if (!obj.contains(name))
        return std::nullopt;
    const QString val = obj.value(name).toString();
    Redactor::instance().registerSecret(val);
    return val;
}

bool SecretVault::remove(const QString &name, QString *error)
{
    if (!m_available) {
        if (error) *error = i18n::tr("secret.backend_unavail");
        return false;
    }
    if (m_backend == VaultBackend::SecretService) {
        const bool ok = runTool(QStringLiteral("secret-tool"),
                                { QStringLiteral("clear"),
                                  QStringLiteral("service"), QStringLiteral("io.github.alexandrezanata.Zabot"),
                                  QStringLiteral("key"), name },
                                QByteArray(), nullptr, error);
        if (ok) dropKey(name);
        return ok;
    }
    if (m_backend == VaultBackend::SystemdCreds) {
        const bool ok = secureDelete(credPath(name));
        if (ok) dropKey(name);
        return ok;
    }
    QFile f(plaintextPath());
    if (!f.open(QIODevice::ReadOnly))
        return false;
    QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
    obj.remove(name);
    QSaveFile sf(plaintextPath());
    if (!sf.open(QIODevice::WriteOnly))
        return false;
    sf.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    if (!sf.commit())
        return false;
    tightenFile(plaintextPath());
    dropKey(name);
    return true;
}

bool SecretVault::secureDelete(const QString &path)
{
    QFileInfo fi(path);
    if (!fi.exists())
        return true;
    const qint64 sz = fi.size();
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) {
        const QByteArray zeros(int(qMin<qint64>(sz, 65536)), '\0');
        qint64 left = sz;
        while (left > 0) {
            const qint64 n = f.write(zeros.constData(), qMin<qint64>(left, zeros.size()));
            if (n <= 0)
                break;
            left -= n;
        }
        f.flush();
        f.close();
    }
    return QFile::remove(path);
}

int SecretVault::migrateLegacyJson(const QString &jsonPath, QString *error)
{
    if (!m_available) {
        if (error) *error = i18n::tr("secret.backend_unavail");
        return -1;
    }
    QFile f(jsonPath);
    if (!f.open(QIODevice::ReadOnly))
        return 0;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    if (!doc.isObject()) {
        if (error) *error = QStringLiteral("Invalid JSON in %1").arg(jsonPath);
        return -1;
    }
    const QJsonObject root = doc.object();
    int migrated = 0;
    for (auto it = root.begin(); it != root.end(); ++it) {
        const QString serialized = it.value().isString()
                ? it.value().toString()
                : QString::fromUtf8(QJsonDocument(it.value().toObject()).toJson(QJsonDocument::Compact));
        if (!put(it.key(), serialized, error))
            return -1;
        const auto check = get(it.key(), error);
        if (!check || *check != serialized) {
            if (error) *error = QStringLiteral("Verification failed after storing %1").arg(it.key());
            return -1;
        }
        ++migrated;
    }
    secureDelete(jsonPath);
    return migrated;
}

} // namespace zabot::secrets
