#pragma once

#include "CoreApi.h"
#include "audit/AuditLog.h"
#include "policy/PolicyEngine.h"
#include "secrets/SecretVault.h"
#include "store/BlobStore.h"
#include "store/StoreWriter.h"

#include <QString>

namespace zabot::dev { class DevService; }

namespace zabot::core {

// Concrete in-process CoreApi used by zabotd (and tests / standalone CLI).
class InProcessCore : public CoreApi
{
    Q_OBJECT
public:
    explicit InProcessCore(QObject *parent = nullptr);
    ~InProcessCore() override;

    bool init(const QString &dataDir, const QString &projectRoot = QString(),
              const QString &managedPolicyDir = QStringLiteral("/etc/zabot-orq/policy.d"),
              QString *error = nullptr);
    void shutdown();

    void call(const QString &method, const QJsonObject &params, Callback cb) override;

    bool isDraining() const { return m_draining; }
    void setDraining(bool draining);
    qint64 latestSeq() const;

    store::StoreWriter &writer() { return m_writer; }
    policy::PolicyEngine &policy() { return m_policy; }
    secrets::SecretVault *vault() { return m_vault.get(); }
    QString dataDir() const { return m_dataDir; }

private:
    static QJsonObject eventToJson(const store::EventRecord &rec);
    bool openReadDb(store::Database &db, QString *error) const;

    QString m_dataDir;
    QString m_dbPath;
    QString m_backupDir;
    QString m_projectRoot;
    store::StoreWriter m_writer;
    policy::PolicyEngine m_policy;
    std::unique_ptr<store::BlobStore> m_blobs;
    std::unique_ptr<secrets::SecretVault> m_vault;
    std::unique_ptr<dev::DevService> m_dev;
    bool m_draining = false;
    bool m_initialized = false;
};

} // namespace zabot::core
