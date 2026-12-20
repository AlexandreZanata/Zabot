#include "PolicyEngine.h"

#include "../i18n/Translator.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QUuid>

#include <sqlite3.h>

namespace zabot::policy {

namespace {

int effectRank(Effect e)
{
    switch (e) {
    case Effect::Deny: return 3;
    case Effect::Ask: return 2;
    case Effect::Allow: return 1;
    }
    return 0;
}

QString stripQuotes(QString v)
{
    v = v.trimmed();
    if (v.size() >= 2 && ((v.startsWith('"') && v.endsWith('"')) || (v.startsWith('\'') && v.endsWith('\''))))
        return v.mid(1, v.size() - 2);
    return v;
}

bool matchesScope(const PolicyRule &r, const QString &agentId, const QString &sessionId)
{
    if (r.scope.isEmpty() || r.scope == QLatin1String("*"))
        return true;
    if (r.layer == Layer::Agent)
        return r.scope == agentId;
    if (r.layer == Layer::Session)
        return r.scope == sessionId;
    return true;
}

} // namespace

QString PolicyEngine::layerName(Layer l)
{
    switch (l) {
    case Layer::Managed: return QStringLiteral("managed");
    case Layer::Project: return QStringLiteral("project");
    case Layer::Agent: return QStringLiteral("agent");
    case Layer::Session: return QStringLiteral("session");
    }
    return QStringLiteral("project");
}

Layer PolicyEngine::parseLayer(const QString &s)
{
    const QString k = s.trimmed().toLower();
    if (k == QLatin1String("managed")) return Layer::Managed;
    if (k == QLatin1String("agent")) return Layer::Agent;
    if (k == QLatin1String("session")) return Layer::Session;
    return Layer::Project;
}

QString PolicyEngine::effectName(Effect e)
{
    switch (e) {
    case Effect::Allow: return QStringLiteral("allow");
    case Effect::Ask: return QStringLiteral("ask");
    case Effect::Deny: return QStringLiteral("deny");
    }
    return QStringLiteral("ask");
}

Effect PolicyEngine::parseEffect(const QString &s)
{
    const QString k = s.trimmed().toLower();
    if (k == QLatin1String("allow")) return Effect::Allow;
    if (k == QLatin1String("deny")) return Effect::Deny;
    return Effect::Ask;
}

bool PolicyEngine::globMatch(const QString &pattern, const QString &text)
{
    if (pattern.isEmpty() || pattern == QLatin1String("*"))
        return true;
    const QString rx = QStringLiteral("^") + QRegularExpression::escape(pattern)
                                                 .replace(QStringLiteral("\\*"), QStringLiteral(".*"))
                                                 .replace(QStringLiteral("\\?"), QStringLiteral(".")) +
                       QStringLiteral("$");
    return QRegularExpression(rx, QRegularExpression::DotMatchesEverythingOption).match(text).hasMatch();
}

void PolicyEngine::attachDatabase(store::Database *db)
{
    if (db && db->isOpen())
        reloadFromDb(*db);
}

bool PolicyEngine::parseTomlFile(const QString &path, Layer layer, QVector<PolicyRule> &outRules,
                                 QSet<QString> &outLocks, QString *error) const
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }

    enum class Section { None, Rule, Locks };
    Section sec = Section::None;
    PolicyRule current;
    int ruleCounter = 0;

    auto flushRule = [&]() {
        if (!current.action.isEmpty()) {
            if (current.ruleId.isEmpty())
                current.ruleId = QStringLiteral("%1-%2").arg(layerName(layer), QString::number(++ruleCounter));
            if (current.target.isEmpty())
                current.target = QStringLiteral("*");
            current.layer = layer;
            outRules.append(current);
        }
        current = PolicyRule();
    };

    while (!f.atEnd()) {
        QString line = QString::fromUtf8(f.readLine()).trimmed();
        const int hashIdx = line.indexOf('#');
        if (hashIdx >= 0 && !line.left(hashIdx).contains('"'))
            line = line.left(hashIdx).trimmed();
        if (line.isEmpty())
            continue;
        if (line == QLatin1String("[[rule]]") || line == QLatin1String("[[rules]]")) {
            if (sec == Section::Rule) flushRule();
            sec = Section::Rule;
            continue;
        }
        if (line == QLatin1String("[locks]")) {
            if (sec == Section::Rule) flushRule();
            sec = Section::Locks;
            continue;
        }
        if (line.startsWith('[')) {
            if (sec == Section::Rule) flushRule();
            sec = Section::None;
            continue;
        }

        const int eq = line.indexOf('=');
        if (eq <= 0)
            continue;
        const QString key = stripQuotes(line.left(eq));
        const QString val = stripQuotes(line.mid(eq + 1));

        if (sec == Section::Rule) {
            if (key == QLatin1String("id") || key == QLatin1String("rule_id"))
                current.ruleId = val;
            else if (key == QLatin1String("action"))
                current.action = val;
            else if (key == QLatin1String("target"))
                current.target = val;
            else if (key == QLatin1String("effect"))
                current.effect = parseEffect(val);
            else if (key == QLatin1String("scope"))
                current.scope = val;
        } else if (sec == Section::Locks && layer == Layer::Managed) {
            if (val.compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0 ||
                val.compare(QStringLiteral("deny"), Qt::CaseInsensitive) == 0 ||
                val.compare(QStringLiteral("ask"), Qt::CaseInsensitive) == 0) {
                outLocks.insert(key);
                if (val.compare(QStringLiteral("deny"), Qt::CaseInsensitive) == 0 ||
                    val.compare(QStringLiteral("ask"), Qt::CaseInsensitive) == 0) {
                    PolicyRule lockedRule;
                    lockedRule.ruleId = QStringLiteral("lock-%1").arg(key);
                    lockedRule.layer = Layer::Managed;
                    lockedRule.action = key;
                    lockedRule.target = QStringLiteral("*");
                    lockedRule.effect = parseEffect(val);
                    outRules.append(std::move(lockedRule));
                }
            }
        }
    }
    if (sec == Section::Rule)
        flushRule();
    return true;
}

bool PolicyEngine::reload(QString *error)
{
    QVector<PolicyRule> loaded;
    QSet<QString> locks;

    // 1. Managed rules from /etc/zabot-orq/policy.d/*.toml (lexicographical order).
    if (!m_managedDir.isEmpty() && QDir(m_managedDir).exists()) {
        const QStringList files = QDir(m_managedDir).entryList({ QStringLiteral("*.toml") }, QDir::Files, QDir::Name);
        for (const QString &name : files) {
            QString err;
            if (!parseTomlFile(m_managedDir + QLatin1Char('/') + name, Layer::Managed, loaded, locks, &err)) {
                if (error) *error = err;
                return false;
            }
        }
    }

    // 2. Project rules from <project>/.zabot/policy.toml.
    if (!m_projectRoot.isEmpty()) {
        const QString projFile = m_projectRoot + QStringLiteral("/.zabot/policy.toml");
        if (QFile::exists(projFile)) {
            QString err;
            if (!parseTomlFile(projFile, Layer::Project, loaded, locks, &err)) {
                if (error) *error = err;
                return false;
            }
        }
    }

    QMutexLocker lock(&m_mutex);
    // Keep previously loaded DB rules (non-managed) when file layers reload.
    for (const PolicyRule &r : m_rules) {
        if (m_dbRuleIds.contains(r.ruleId))
            loaded.append(r);
    }
    m_rules = std::move(loaded);
    m_lockedActions = std::move(locks);
    return true;
}

bool PolicyEngine::reloadFromDb(store::Database &db, QString *error)
{
    QVector<PolicyRule> dbRules;
    QStringList dbIds;
    store::Statement st(db,
                        "SELECT rule_id, layer, effect, action, target, scope, created_at_ms "
                        "FROM po_rules ORDER BY created_at_ms ASC;",
                        error);
    if (!st.valid())
        return false;
    while (st.step() == SQLITE_ROW) {
        PolicyRule r;
        r.ruleId = st.colText(0);
        r.layer = parseLayer(st.colText(1));
        r.effect = parseEffect(st.colText(2));
        r.action = st.colText(3);
        r.target = st.colText(4);
        r.scope = st.colText(5);
        r.createdAtMs = st.colInt64(6);
        dbIds.append(r.ruleId);
        dbRules.append(std::move(r));
    }

    QMutexLocker lock(&m_mutex);
    QVector<PolicyRule> kept;
    for (const PolicyRule &r : m_rules) {
        if (!m_dbRuleIds.contains(r.ruleId))
            kept.append(r);
    }
    for (PolicyRule &r : dbRules)
        kept.append(std::move(r));
    m_rules = std::move(kept);
    m_dbRuleIds = std::move(dbIds);
    return true;
}

bool PolicyEngine::isActionLocked(const QString &action) const
{
    QMutexLocker lock(&m_mutex);
    for (const QString &pat : m_lockedActions) {
        if (globMatch(pat, action))
            return true;
    }
    return false;
}

PolicyDecision PolicyEngine::evaluate(const QString &action, const QString &target,
                                      const QString &agentId, const QString &sessionId) const
{
    QMutexLocker lock(&m_mutex);

    bool actionLocked = false;
    for (const QString &pat : m_lockedActions) {
        if (globMatch(pat, action)) {
            actionLocked = true;
            break;
        }
    }

    bool matched = false;
    Layer bestLayer = Layer::Session;
    PolicyDecision best;

    for (const PolicyRule &r : m_rules) {
        if (!globMatch(r.action, action))
            continue;
        if (!globMatch(r.target, target))
            continue;
        if (!matchesScope(r, agentId, sessionId))
            continue;
        if (actionLocked && r.layer != Layer::Managed)
            continue;

        if (!matched || int(r.layer) > int(bestLayer) ||
            (r.layer == bestLayer && effectRank(r.effect) > effectRank(best.effect))) {
            matched = true;
            bestLayer = r.layer;
            best.effect = r.effect;
            best.layer = r.layer;
            best.ruleId = r.ruleId;
            best.locked = (r.layer == Layer::Managed && actionLocked);
            best.isDefault = false;
            best.reason = i18n::tr("policy.decision_rule", { effectName(r.effect), r.ruleId, layerName(r.layer) });
        }
    }

    if (matched)
        return best;

    // Built-in safe defaults (ADR-0003 / security.md).
    if (action == QLatin1String("git.push") || action == QLatin1String("pr.merge") ||
        action.startsWith(QLatin1String("secret.use:"))) {
        PolicyDecision d;
        d.effect = Effect::Ask;
        d.layer = Layer::Project;
        d.isDefault = true;
        d.locked = actionLocked;
        d.reason = i18n::tr("policy.default_ask", { action });
        return d;
    }

    PolicyDecision allow;
    allow.effect = Effect::Allow;
    allow.layer = Layer::Session;
    allow.isDefault = true;
    allow.locked = actionLocked;
    allow.reason = i18n::tr("policy.default_allow", { action });
    return allow;
}

bool PolicyEngine::addRule(PolicyRule rule, store::Database *db, QString *error)
{
    if (rule.action.isEmpty()) {
        if (error) *error = i18n::tr("policy.action_required");
        return false;
    }
    if (rule.ruleId.isEmpty())
        rule.ruleId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (rule.target.isEmpty())
        rule.target = QStringLiteral("*");
    if (rule.createdAtMs <= 0)
        rule.createdAtMs = QDateTime::currentMSecsSinceEpoch();

    if (rule.layer != Layer::Managed && isActionLocked(rule.action)) {
        if (error) *error = i18n::tr("policy.locked_by_managed", { rule.action });
        return false;
    }

    if (db && db->isOpen()) {
        store::Statement ins(*db,
                             "INSERT OR REPLACE INTO po_rules(rule_id, layer, effect, action, target, scope, created_at_ms) "
                             "VALUES(?1,?2,?3,?4,?5,?6,?7);",
                             error);
        if (!ins.valid())
            return false;
        ins.bindText(1, rule.ruleId);
        ins.bindText(2, layerName(rule.layer));
        ins.bindText(3, effectName(rule.effect));
        ins.bindText(4, rule.action);
        ins.bindText(5, rule.target);
        ins.bindText(6, rule.scope);
        ins.bindInt64(7, rule.createdAtMs);
        if (ins.step() != SQLITE_DONE) {
            if (error) *error = db->lastError();
            return false;
        }
    }

    QMutexLocker lock(&m_mutex);
    for (int i = 0; i < m_rules.size(); ++i) {
        if (m_rules[i].ruleId == rule.ruleId) {
            m_rules[i] = rule;
            if (db && !m_dbRuleIds.contains(rule.ruleId))
                m_dbRuleIds.append(rule.ruleId);
            return true;
        }
    }
    m_rules.append(rule);
    if (db)
        m_dbRuleIds.append(rule.ruleId);
    return true;
}

bool PolicyEngine::removeRule(const QString &ruleId, store::Database *db, QString *error)
{
    {
        QMutexLocker lock(&m_mutex);
        for (const PolicyRule &r : m_rules) {
            if (r.ruleId == ruleId && r.layer == Layer::Managed) {
                if (error) *error = i18n::tr("policy.cannot_remove_managed", { ruleId });
                return false;
            }
        }
    }
    if (db && db->isOpen()) {
        store::Statement del(*db, "DELETE FROM po_rules WHERE rule_id = ?1 AND layer != 'managed';", error);
        if (!del.valid())
            return false;
        del.bindText(1, ruleId);
        if (del.step() != SQLITE_DONE) {
            if (error) *error = db->lastError();
            return false;
        }
    }
    QMutexLocker lock(&m_mutex);
    for (int i = m_rules.size() - 1; i >= 0; --i) {
        if (m_rules[i].ruleId == ruleId)
            m_rules.removeAt(i);
    }
    m_dbRuleIds.removeAll(ruleId);
    return true;
}

QVector<PolicyRule> PolicyEngine::rules() const
{
    QMutexLocker lock(&m_mutex);
    return m_rules;
}

bool PolicyEngine::recordApproval(store::Database &db, const QString &taskId, const QString &action,
                                  const QString &target, const QString &acpOptionId,
                                  const QString &decidedBy, const QString &workspaceScope,
                                  QString *error)
{
    const QString approvalId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString norm = acpOptionId.trimmed().toLower();
    QString ruleId;
    QString status = QStringLiteral("rejected");
    if (norm == QLatin1String("allow_once") || norm == QLatin1String("allow_always"))
        status = QStringLiteral("approved");

    if (norm == QLatin1String("allow_always") || norm == QLatin1String("reject_always")) {
        PolicyRule r;
        r.ruleId = QStringLiteral("approval-%1").arg(approvalId.left(12));
        r.layer = Layer::Project;
        r.effect = (norm == QLatin1String("allow_always")) ? Effect::Allow : Effect::Deny;
        r.action = action;
        r.target = target.isEmpty() ? QStringLiteral("*") : target;
        r.scope = workspaceScope;
        if (!isActionLocked(action)) {
            if (addRule(r, &db, error))
                ruleId = r.ruleId;
        }
    }

    store::Statement ins(db,
                         "INSERT INTO po_approvals(approval_id, task_id, action, target, status, "
                         "decided_by_rule_id, decided_by, decided_at_ms) VALUES(?1,?2,?3,?4,?5,?6,?7,?8);",
                         error);
    if (!ins.valid())
        return false;
    ins.bindText(1, approvalId);
    ins.bindTextOrNull(2, taskId);
    ins.bindText(3, action);
    ins.bindText(4, target);
    ins.bindText(5, status);
    ins.bindTextOrNull(6, ruleId);
    ins.bindText(7, decidedBy);
    ins.bindInt64(8, QDateTime::currentMSecsSinceEpoch());
    if (ins.step() != SQLITE_DONE) {
        if (error) *error = db.lastError();
        return false;
    }
    return true;
}

ToolPinStatus PolicyEngine::verifyOrPinTool(store::Database &db, const QString &serverName,
                                            const QString &toolName, const QString &schemaJson,
                                            bool approveIfNew, QString *storedSha,
                                            QString *actualSha, QString *error) const
{
    const QString sha = QString::fromLatin1(
        QCryptographicHash::hash(schemaJson.toUtf8(), QCryptographicHash::Sha256).toHex());
    if (actualSha) *actualSha = sha;

    store::Statement sel(db,
                         "SELECT approved_sha256 FROM po_tool_definitions WHERE server_name = ?1 AND tool_name = ?2;",
                         error);
    if (!sel.valid())
        return ToolPinStatus::Unpinned;
    sel.bindText(1, serverName);
    sel.bindText(2, toolName);
    if (sel.step() == SQLITE_ROW) {
        const QString pinned = sel.colText(0);
        if (storedSha) *storedSha = pinned;
        return (pinned == sha) ? ToolPinStatus::Match : ToolPinStatus::Changed;
    }

    if (!approveIfNew)
        return ToolPinStatus::Unpinned;

    store::Statement ins(db,
                         "INSERT INTO po_tool_definitions(server_name, tool_name, approved_sha256, approved_at_ms) "
                         "VALUES(?1, ?2, ?3, ?4);",
                         error);
    if (!ins.valid())
        return ToolPinStatus::Unpinned;
    ins.bindText(1, serverName);
    ins.bindText(2, toolName);
    ins.bindText(3, sha);
    ins.bindInt64(4, QDateTime::currentMSecsSinceEpoch());
    if (ins.step() != SQLITE_DONE) {
        if (error) *error = db.lastError();
        return ToolPinStatus::Unpinned;
    }
    if (storedSha) *storedSha = sha;
    return ToolPinStatus::Pinned;
}

} // namespace zabot::policy
