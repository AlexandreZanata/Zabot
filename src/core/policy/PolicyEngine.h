#pragma once

#include "../store/Database.h"

#include <QMutex>
#include <QSet>
#include <QString>
#include <QVector>

namespace zabot::policy {

enum class Layer { Session = 0, Agent = 1, Project = 2, Managed = 3 };
enum class Effect { Allow, Ask, Deny };
enum class ToolPinStatus { Match, Pinned, Unpinned, Changed };

struct PolicyRule {
    QString ruleId;
    Layer layer = Layer::Project;
    Effect effect = Effect::Ask;
    QString action;   // e.g. fs.read, fs.write, exec, net.connect, mcp.call:srv/tool, git.push, pr.merge
    QString target;   // glob pattern, e.g. "*", "/tmp/*", "github.com"
    QString scope;    // agentId, sessionId, or workspace path (empty = global in layer)
    qint64 createdAtMs = 0;
};

struct PolicyDecision {
    Effect effect = Effect::Allow;
    Layer layer = Layer::Session;
    QString ruleId;
    QString reason;
    bool locked = false;
    bool isDefault = false;
};

// Layered enterprise policy engine (ADR-0003, ADR-0016, INV-08):
//   precedence: Managed (/etc/zabot-orq/policy.d/*.toml with [locks]) > Project (.zabot/policy.toml)
//               > Agent > Session
//   tie-break at equal layer: Deny > Ask > Allow
class PolicyEngine
{
public:
    PolicyEngine() = default;

    void setManagedDir(const QString &dir) { m_managedDir = dir; }
    void setProjectRoot(const QString &root) { m_projectRoot = root; }
    void attachDatabase(store::Database *db);

    bool reload(QString *error = nullptr);
    bool reloadFromDb(store::Database &db, QString *error = nullptr);

    PolicyDecision evaluate(const QString &action, const QString &target = QString(),
                            const QString &agentId = QString(), const QString &sessionId = QString()) const;

    bool isActionLocked(const QString &action) const;

    // Rule persistence (po_rules). Managed rules cannot be removed at runtime.
    bool addRule(PolicyRule rule, store::Database *db = nullptr, QString *error = nullptr);
    bool removeRule(const QString &ruleId, store::Database *db = nullptr, QString *error = nullptr);
    QVector<PolicyRule> rules() const;

    // Approval tracking (po_approvals) and ACP option mapping (allow_once, allow_always, reject_once, reject_always).
    bool recordApproval(store::Database &db, const QString &taskId, const QString &action,
                        const QString &target, const QString &acpOptionId,
                        const QString &decidedBy, const QString &workspaceScope = QString(),
                        QString *error = nullptr);

    // MCP tool schema pinning (po_tool_definitions) to detect silent rug-pull changes.
    ToolPinStatus verifyOrPinTool(store::Database &db, const QString &serverName,
                                  const QString &toolName, const QString &schemaJson,
                                  bool approveIfNew = false, QString *storedSha = nullptr,
                                  QString *actualSha = nullptr, QString *error = nullptr) const;

    static QString layerName(Layer l);
    static Layer parseLayer(const QString &s);
    static QString effectName(Effect e);
    static Effect parseEffect(const QString &s);
    static bool globMatch(const QString &pattern, const QString &text);

private:
    bool parseTomlFile(const QString &path, Layer layer, QVector<PolicyRule> &outRules,
                       QSet<QString> &outLocks, QString *error) const;

    mutable QMutex m_mutex;
    QString m_managedDir = QStringLiteral("/etc/zabot-orq/policy.d");
    QString m_projectRoot;
    QVector<PolicyRule> m_rules;
    QSet<QString> m_lockedActions;
    QStringList m_dbRuleIds;
};

} // namespace zabot::policy
