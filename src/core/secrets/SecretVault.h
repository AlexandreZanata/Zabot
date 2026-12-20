#pragma once

#include <QMutex>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

namespace zabot::secrets {

// Redacts known secret values and common token/API-key patterns from logs, transcripts, and events (INV-09).
class Redactor
{
public:
    static Redactor &instance();

    void registerSecret(const QString &value);
    void clearSecrets();
    QString redact(const QString &input) const;
    QByteArray redactBytes(const QByteArray &input) const;

private:
    mutable QMutex m_mutex;
    QStringList m_literals;
};

enum class VaultBackend { Auto, SecretService, SystemdCreds, PlaintextFile };

// Multi-backend credential vault (ADR-0003, ADR-0016, INV-09):
//   1. Secret Service (`secret-tool`, GNOME Keyring / KWallet / KeePassXC)
//   2. `systemd-creds` (headless / devbox)
//   3. Explicit opt-in 0600 file (only when ZABOT_ALLOW_PLAINTEXT_VAULT=1 or PlaintextFile selected)
class SecretVault
{
public:
    explicit SecretVault(const QString &dataDir, VaultBackend preferred = VaultBackend::Auto);

    VaultBackend activeBackend() const { return m_backend; }
    QString backendName() const;
    bool available() const { return m_available; }

    bool put(const QString &name, const QString &value, QString *error = nullptr);
    std::optional<QString> get(const QString &name, QString *error = nullptr) const;
    bool remove(const QString &name, QString *error = nullptr);
    QStringList listKeys() const;

    // Migrates plain-text connectors/secrets.json into the active vault, verifying every stored key
    // before overwriting and removing the plain-text source file.
    int migrateLegacyJson(const QString &jsonPath, QString *error = nullptr);

    // Securely overwrites a file with zeros before unlinking it.
    static bool secureDelete(const QString &path);

private:
    bool detectBackend(VaultBackend preferred);
    QString credPath(const QString &name) const;
    QString plaintextPath() const;
    QString indexPath() const;
    void recordKey(const QString &name) const;
    void dropKey(const QString &name) const;
    bool runTool(const QString &program, const QStringList &args, const QByteArray &stdinData,
                 QByteArray *stdoutData, QString *error) const;

    QString m_dataDir;
    QString m_vaultDir;
    VaultBackend m_backend = VaultBackend::Auto;
    bool m_available = false;
};

} // namespace zabot::secrets
