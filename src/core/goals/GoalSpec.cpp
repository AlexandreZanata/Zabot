#include "GoalSpec.h"

#include "Sandbox.h"
#include "AdaptiveSwarm.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

namespace zabot::goals {

namespace {

const QSet<QString> kTopKeys{ "$schema", "version", "name", "instructions", "project", "goal", "agents",
                              "roles", "graph", "loop", "monitor", "resilience", "permissions", "workspace", "sandbox" };

class Reader {
public:
    explicit Reader(QStringList *errors) : m_errors(errors) {}

    void error(const QString &msg) { m_errors->append(msg); }

    void unknownKeys(const QJsonObject &o, const QSet<QString> &allowed, const QString &where)
    {
        for (auto it = o.begin(); it != o.end(); ++it) {
            if (!allowed.contains(it.key()))
                error(QStringLiteral("%1: campo desconhecido \"%2\".").arg(where, it.key()));
        }
    }

    QString str(const QJsonObject &o, const QString &key, const QString &where, bool required,
                const QString &def = QString())
    {
        if (!o.contains(key)) {
            if (required)
                error(QStringLiteral("%1: \"%2\" é obrigatório.").arg(where, key));
            return def;
        }
        const QJsonValue v = o.value(key);
        if (!v.isString()) {
            error(QStringLiteral("%1: \"%2\" deve ser texto.").arg(where, key));
            return def;
        }
        const QString s = v.toString().trimmed();
        if (required && s.isEmpty())
            error(QStringLiteral("%1: \"%2\" não pode ser vazio.").arg(where, key));
        return s;
    }

    int integer(const QJsonObject &o, const QString &key, const QString &where, int def, int min, int max)
    {
        if (!o.contains(key))
            return def;
        const QJsonValue v = o.value(key);
        const double d = v.toDouble(-1e18);
        if (!v.isDouble() || d != double(qint64(d)) || d < min || d > max) {
            error(QStringLiteral("%1: \"%2\" deve ser inteiro entre %3 e %4.").arg(where, key).arg(min).arg(max));
            return def;
        }
        return int(d);
    }

    double number(const QJsonObject &o, const QString &key, const QString &where, double def, double min)
    {
        if (!o.contains(key))
            return def;
        const QJsonValue v = o.value(key);
        if (!v.isDouble() || v.toDouble() < min) {
            error(QStringLiteral("%1: \"%2\" deve ser número ≥ %3.").arg(where, key).arg(min));
            return def;
        }
        return v.toDouble();
    }

    bool boolean(const QJsonObject &o, const QString &key, const QString &where, bool def)
    {
        if (!o.contains(key))
            return def;
        if (!o.value(key).isBool()) {
            error(QStringLiteral("%1: \"%2\" deve ser true ou false.").arg(where, key));
            return def;
        }
        return o.value(key).toBool();
    }

    QJsonObject object(const QJsonObject &o, const QString &key, const QString &where, bool required)
    {
        if (!o.contains(key)) {
            if (required)
                error(QStringLiteral("%1: \"%2\" é obrigatório.").arg(where, key));
            return {};
        }
        if (!o.value(key).isObject()) {
            error(QStringLiteral("%1: \"%2\" deve ser um objeto.").arg(where, key));
            return {};
        }
        return o.value(key).toObject();
    }

    QStringList strings(const QJsonObject &o, const QString &key, const QString &where)
    {
        QStringList out;
        if (!o.contains(key))
            return out;
        if (!o.value(key).isArray()) {
            error(QStringLiteral("%1: \"%2\" deve ser uma lista de textos.").arg(where, key));
            return out;
        }
        for (const QJsonValue &v : o.value(key).toArray()) {
            if (!v.isString()) {
                error(QStringLiteral("%1: \"%2\" deve conter só textos.").arg(where, key));
                continue;
            }
            out << v.toString();
        }
        return out;
    }

private:
    QStringList *m_errors;
};

const QRegularExpression kSlug(QStringLiteral("^[a-z0-9][a-z0-9-]{0,62}$"));
const QRegularExpression kId(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_-]{0,63}$"));

} // namespace

bool GoalSpec::sandboxEnabled() const
{
    return sandbox.mode != SandboxMode::None && sandbox::available();
}

const char *assignName(AssignStrategy a)
{
    switch (a) {
    case AssignStrategy::Rotate: return "rotate";
    case AssignStrategy::Spread: return "spread";
    case AssignStrategy::Failover: return "failover";
    }
    return "rotate";
}

int GoalSpec::nodeIndex(const QString &id) const
{
    for (int i = 0; i < nodes.size(); ++i) {
        if (nodes[i].id == id)
            return i;
    }
    return -1;
}

bool GoalSpec::isAncestor(int ancestor, int node) const
{
    if (ancestor < 0 || node < 0 || ancestor == node)
        return false;
    QVector<int> stack = preds.value(node);
    QSet<int> seen;
    while (!stack.isEmpty()) {
        const int n = stack.takeLast();
        if (n == ancestor)
            return true;
        if (seen.contains(n))
            continue;
        seen.insert(n);
        stack += preds.value(n);
    }
    return false;
}

QString GoalSpec::directionLabel() const
{
    return metric.direction == Direction::Minimize ? QStringLiteral("minimizar") : QStringLiteral("maximizar");
}

QString GoalSpec::metricLabel() const
{
    QString s = directionLabel();
    if (!metric.command.isEmpty())
        s += QStringLiteral(" a saída de `%1`").arg(metric.command);
    else
        s += QStringLiteral(" a nota do juiz (papel %1)").arg(metric.judgeRole);
    if (metric.target)
        s += QStringLiteral("; alvo %1 %2").arg(metric.direction == Direction::Minimize ? "≤" : "≥")
                 .arg(*metric.target);
    else
        s += QStringLiteral("; sem alvo (melhorar sempre)");
    if (metric.paired)
        s += QStringLiteral("; comparação pareada (candidato e melhor nas mesmas entradas)");
    return s;
}

std::optional<GoalSpec> loadGoalSpec(const QString &path, QStringList *errors)
{
    Reader r(errors);
    GoalSpec spec;
    const QFileInfo fi(path);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        r.error(QStringLiteral("Não foi possível ler %1.").arg(path));
        return std::nullopt;
    }
    const QByteArray bytes = f.readAll();
    QJsonParseError perr{};
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
        r.error(QStringLiteral("%1 não é um JSON válido: %2 (posição %3).")
                    .arg(path, perr.errorString()).arg(perr.offset));
        return std::nullopt;
    }
    const QJsonObject o = doc.object();
    spec.raw = o;
    spec.specPath = fi.absoluteFilePath();
    spec.specDir = fi.absolutePath();
    spec.specHash = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
    const QDir dir(spec.specDir);

    r.unknownKeys(o, kTopKeys, QStringLiteral("goal.json"));
    if (o.value("version").toInt(0) != 1)
        r.error(QStringLiteral("goal.json: \"version\" deve ser 1."));

    spec.name = r.str(o, "name", "goal.json", true);
    if (!spec.name.isEmpty() && !kSlug.match(spec.name).hasMatch())
        r.error(QStringLiteral("goal.json: \"name\" deve ter só minúsculas, dígitos e hífens (até 63)."));

    const QString instr = r.str(o, "instructions", "goal.json", true);
    if (!instr.isEmpty()) {
        spec.instructionsPath = QDir::cleanPath(dir.absoluteFilePath(instr));
        if (!QFileInfo(spec.instructionsPath).isFile())
            r.error(QStringLiteral("instructions: arquivo não encontrado: %1").arg(spec.instructionsPath));
    }
    const QString project = r.str(o, "project", "goal.json", false, QStringLiteral("."));
    spec.projectPath = QDir::cleanPath(dir.absoluteFilePath(project));
    if (!QFileInfo(spec.projectPath).isDir())
        r.error(QStringLiteral("project: diretório não encontrado: %1").arg(spec.projectPath));

    // --- goal ---
    const QJsonObject goal = r.object(o, "goal", "goal.json", true);
    r.unknownKeys(goal, { "description", "metric", "verify" }, QStringLiteral("goal"));
    spec.goalDescription = r.str(goal, "description", "goal", true);
    const QJsonObject metric = r.object(goal, "metric", "goal", true);
    r.unknownKeys(metric, { "command", "judge", "rubric", "pattern", "direction", "target", "min_delta", "timeout_s", "baseline", "samples", "aggregate",
                            "confirm_samples", "paired" },
                  QStringLiteral("goal.metric"));
    spec.metric.command = r.str(metric, "command", "goal.metric", false);
    spec.metric.judgeRole = r.str(metric, "judge", "goal.metric", false);
    spec.metric.rubric = r.str(metric, "rubric", "goal.metric", false);
    spec.metric.pattern = r.str(metric, "pattern", "goal.metric", false);
    if (spec.metric.command.isEmpty() == spec.metric.judgeRole.isEmpty())
        r.error(QStringLiteral("goal.metric: defina exatamente um entre \"command\" e \"judge\"."));
    if (!spec.metric.command.isEmpty()) {
        if (spec.metric.pattern.isEmpty()) {
            r.error(QStringLiteral("goal.metric: \"pattern\" é obrigatório com \"command\"."));
        } else {
            const QRegularExpression re(spec.metric.pattern, QRegularExpression::MultilineOption);
            if (!re.isValid())
                r.error(QStringLiteral("goal.metric.pattern inválido: %1").arg(re.errorString()));
            else if (re.captureCount() < 1)
                r.error(QStringLiteral("goal.metric.pattern precisa de um grupo de captura com o número."));
        }
    }
    const QString direction = r.str(metric, "direction", "goal.metric", true);
    if (direction == QLatin1String("minimize"))
        spec.metric.direction = Direction::Minimize;
    else if (direction == QLatin1String("maximize"))
        spec.metric.direction = Direction::Maximize;
    else if (!direction.isEmpty())
        r.error(QStringLiteral("goal.metric.direction deve ser \"minimize\" ou \"maximize\"."));
    if (metric.contains("target")) {
        if (!metric.value("target").isDouble())
            r.error(QStringLiteral("goal.metric.target deve ser número."));
        else
            spec.metric.target = metric.value("target").toDouble();
    }
    spec.metric.minDelta = r.number(metric, "min_delta", "goal.metric", 0.0, 0.0);
    spec.metric.timeoutS = r.integer(metric, "timeout_s", "goal.metric", 900, 1, 7 * 24 * 3600);
    const QString baseline = r.str(metric, "baseline", "goal.metric", false, QStringLiteral("required"));
    if (baseline == QLatin1String("required"))
        spec.metric.baselineRequired = true;
    else if (baseline == QLatin1String("optional"))
        spec.metric.baselineRequired = false;
    else
        r.error(QStringLiteral("goal.metric.baseline deve ser \"required\" ou \"optional\"."));
    spec.metric.samples = r.integer(metric, "samples", "goal.metric", 1, 1, 25);
    const QString aggregate = r.str(metric, "aggregate", "goal.metric", false, QStringLiteral("median"));
    if (aggregate == QLatin1String("median"))
        spec.metric.aggregate = MetricSpec::Aggregate::Median;
    else if (aggregate == QLatin1String("min"))
        spec.metric.aggregate = MetricSpec::Aggregate::Min;
    else if (aggregate == QLatin1String("max"))
        spec.metric.aggregate = MetricSpec::Aggregate::Max;
    else if (aggregate == QLatin1String("mean"))
        spec.metric.aggregate = MetricSpec::Aggregate::Mean;
    else
        r.error(QStringLiteral("goal.metric.aggregate deve ser \"median\", \"min\", \"max\" ou \"mean\"."));
    if (!spec.metric.judgeRole.isEmpty() && spec.metric.samples > 1)
        r.error(QStringLiteral("goal.metric.samples só vale para métricas por comando (o juiz já é um agente)."));
    spec.metric.confirmSamples = r.integer(metric, "confirm_samples", "goal.metric", 0, 0, 25);
    if (spec.metric.confirmSamples > 0 && !spec.metric.judgeRole.isEmpty())
        r.error(QStringLiteral("goal.metric.confirm_samples só vale para métricas por comando."));
    if (spec.metric.confirmSamples > 0 && !spec.metric.target)
        r.error(QStringLiteral("goal.metric.confirm_samples exige goal.metric.target (confirma a meta)."));
    spec.metric.paired = r.boolean(metric, "paired", "goal.metric", false);
    if (spec.metric.paired && !spec.metric.judgeRole.isEmpty())
        r.error(QStringLiteral("goal.metric.paired só vale para métricas por comando (o juiz não usa sementes)."));

    if (goal.contains("verify")) {
        const QJsonObject v = r.object(goal, "verify", "goal", false);
        r.unknownKeys(v, { "command", "timeout_s", "repair_turns" }, QStringLiteral("goal.verify"));
        VerifySpec vs;
        vs.command = r.str(v, "command", "goal.verify", true);
        vs.timeoutS = r.integer(v, "timeout_s", "goal.verify", 1800, 1, 7 * 24 * 3600);
        vs.repairTurns = r.integer(v, "repair_turns", "goal.verify", 0, 0, 3);
        spec.verify = vs;
    }

    // --- agents ---
    const QJsonObject agents = r.object(o, "agents", "goal.json", true);
    if (agents.isEmpty())
        r.error(QStringLiteral("agents: declare ao menos um perfil de agente nativo."));
    for (auto it = agents.begin(); it != agents.end(); ++it) {
        const QString where = QStringLiteral("agents.%1").arg(it.key());
        if (!kId.match(it.key()).hasMatch())
            r.error(QStringLiteral("%1: id inválido (letras, dígitos, _ e -).").arg(where));
        if (!it.value().isObject()) {
            r.error(QStringLiteral("%1 deve ser um objeto.").arg(where));
            continue;
        }
        const QJsonObject a = it.value().toObject();
        r.unknownKeys(a, { "agent", "model", "effort", "mode", "command", "args", "env", "account_dir",
                           "sandbox_writable", "sandbox_readable" }, where);
        AgentProfile p;
        p.id = it.key();
        p.agent = r.str(a, "agent", where, true);
        p.model = r.str(a, "model", where, false);
        p.effort = r.str(a, "effort", where, false);
        p.mode = r.str(a, "mode", where, false);
        p.command = r.str(a, "command", where, true);
        p.args = r.strings(a, "args", where);
        const QJsonObject env = r.object(a, "env", where, false);
        for (auto e = env.begin(); e != env.end(); ++e) {
            if (!e.value().isString())
                r.error(QStringLiteral("%1.env.%2 deve ser texto.").arg(where, e.key()));
            else
                p.env.insert(e.key(), e.value().toString());
        }
        const QString acc = r.str(a, "account_dir", where, false);
        if (!acc.isEmpty())
            p.accountDir = QDir::cleanPath(dir.absoluteFilePath(QString(acc).replace(QLatin1String("~/"), QDir::homePath() + "/")));
        p.sandboxWritable = r.strings(a, "sandbox_writable", where);
        p.sandboxReadable = r.strings(a, "sandbox_readable", where);
        if (!p.accountDir.isEmpty())
            p.sandboxWritable << p.accountDir;
        spec.agents.insert(p.id, p);
    }

    // --- roles ---
    const QJsonObject roles = r.object(o, "roles", "goal.json", true);
    if (roles.isEmpty())
        r.error(QStringLiteral("roles: declare ao menos um papel."));
    for (auto it = roles.begin(); it != roles.end(); ++it) {
        const QString where = QStringLiteral("roles.%1").arg(it.key());
        if (!kId.match(it.key()).hasMatch())
            r.error(QStringLiteral("%1: id inválido (letras, dígitos, _ e -).").arg(where));
        if (!it.value().isObject()) {
            r.error(QStringLiteral("%1 deve ser um objeto.").arg(where));
            continue;
        }
        const QJsonObject ro = it.value().toObject();
        r.unknownKeys(ro, { "agents", "assign" }, where);
        RoleSpec role;
        role.id = it.key();
        role.agents = r.strings(ro, "agents", where);
        if (role.agents.isEmpty())
            r.error(QStringLiteral("%1.agents: liste ao menos um perfil.").arg(where));
        for (const QString &a : std::as_const(role.agents)) {
            if (!spec.agents.contains(a))
                r.error(QStringLiteral("%1.agents: perfil \"%2\" não existe em \"agents\".").arg(where, a));
        }
        const QString assign = r.str(ro, "assign", where, false, QStringLiteral("rotate"));
        if (assign == QLatin1String("rotate"))
            role.assign = AssignStrategy::Rotate;
        else if (assign == QLatin1String("spread"))
            role.assign = AssignStrategy::Spread;
        else if (assign == QLatin1String("failover"))
            role.assign = AssignStrategy::Failover;
        else
            r.error(QStringLiteral("%1.assign deve ser \"rotate\", \"spread\" ou \"failover\".").arg(where));
        spec.roles.insert(role.id, role);
    }
    if (!spec.metric.judgeRole.isEmpty() && !spec.roles.contains(spec.metric.judgeRole))
        r.error(QStringLiteral("goal.metric.judge: papel \"%1\" não existe em \"roles\".").arg(spec.metric.judgeRole));

    // --- graph ---
    const QJsonObject graph = r.object(o, "graph", "goal.json", true);
    r.unknownKeys(graph, { "lanes", "nodes", "edges", "adaptive" }, QStringLiteral("graph"));
    spec.adaptive = r.boolean(graph, "adaptive", "graph", false);
    spec.lanes = r.integer(graph, "lanes", "graph", 1, 1, 16);
    const QJsonArray nodes = graph.value("nodes").toArray();
    if (nodes.isEmpty())
        r.error(QStringLiteral("graph.nodes: declare ao menos um nó."));
    QSet<QString> nodeIds;
    for (int i = 0; i < nodes.size(); ++i) {
        const QString where = QStringLiteral("graph.nodes[%1]").arg(i);
        if (!nodes[i].isObject()) {
            r.error(QStringLiteral("%1 deve ser um objeto.").arg(where));
            continue;
        }
        const QJsonObject no = nodes[i].toObject();
        r.unknownKeys(no, { "id", "type", "role", "access", "task", "continue", "command", "on_fail", "timeout_s" }, where);
        NodeSpec n;
        n.id = r.str(no, "id", where, true);
        if (!n.id.isEmpty() && !kId.match(n.id).hasMatch())
            r.error(QStringLiteral("%1.id inválido (letras, dígitos, _ e -).").arg(where));
        if (nodeIds.contains(n.id))
            r.error(QStringLiteral("%1.id repetido: %2").arg(where, n.id));
        nodeIds.insert(n.id);
        const QString type = r.str(no, "type", where, false, QStringLiteral("agent"));
        n.timeoutS = r.integer(no, "timeout_s", where, 0, 0, 7 * 24 * 3600);
        if (type == QLatin1String("agent")) {
            n.type = NodeType::Agent;
            n.role = r.str(no, "role", where, false);
            n.task = r.str(no, "task", where, true);
            n.continueFrom = r.str(no, "continue", where, false);
            const QString access = r.str(no, "access", where, false, QStringLiteral("write"));
            if (access == QLatin1String("read"))
                n.access = NodeAccess::Read;
            else if (access == QLatin1String("write"))
                n.access = NodeAccess::Write;
            else
                r.error(QStringLiteral("%1.access deve ser \"read\" ou \"write\".").arg(where));
            if (n.role.isEmpty() && n.continueFrom.isEmpty())
                r.error(QStringLiteral("%1: nó de agente precisa de \"role\" (ou de \"continue\").").arg(where));
            if (!n.role.isEmpty() && !spec.roles.contains(n.role))
                r.error(QStringLiteral("%1.role: papel \"%2\" não existe em \"roles\".").arg(where, n.role));
            for (const char *k : { "command", "on_fail" }) {
                if (no.contains(QLatin1String(k)))
                    r.error(QStringLiteral("%1: \"%2\" só vale para nós do tipo command.").arg(where, QLatin1String(k)));
            }
        } else if (type == QLatin1String("command")) {
            n.type = NodeType::Command;
            n.command = r.str(no, "command", where, true);
            const QString onFail = r.str(no, "on_fail", where, false, QStringLiteral("discard"));
            if (onFail == QLatin1String("discard"))
                n.onFail = OnFail::Discard;
            else if (onFail == QLatin1String("continue"))
                n.onFail = OnFail::Continue;
            else
                r.error(QStringLiteral("%1.on_fail deve ser \"discard\" ou \"continue\".").arg(where));
            for (const char *k : { "role", "access", "task", "continue" }) {
                if (no.contains(QLatin1String(k)))
                    r.error(QStringLiteral("%1: \"%2\" só vale para nós do tipo agent.").arg(where, QLatin1String(k)));
            }
        } else {
            r.error(QStringLiteral("%1.type deve ser \"agent\" ou \"command\".").arg(where));
        }
        spec.nodes.append(n);
    }
    spec.preds.fill({}, spec.nodes.size());
    const QJsonArray edges = graph.value("edges").toArray();
    for (int i = 0; i < edges.size(); ++i) {
        const QJsonArray e = edges[i].toArray();
        if (e.size() != 2 || !e[0].isString() || !e[1].isString()) {
            r.error(QStringLiteral("graph.edges[%1] deve ser [\"origem\", \"destino\"].").arg(i));
            continue;
        }
        const int a = spec.nodeIndex(e[0].toString());
        const int b = spec.nodeIndex(e[1].toString());
        if (a < 0 || b < 0) {
            r.error(QStringLiteral("graph.edges[%1]: nó inexistente.").arg(i));
            continue;
        }
        if (a == b) {
            r.error(QStringLiteral("graph.edges[%1]: aresta de um nó para ele mesmo.").arg(i));
            continue;
        }
        if (!spec.preds[b].contains(a)) {
            spec.preds[b].append(a);
            spec.edges.append({ a, b });
        }
    }
    // Topological order (Kahn) and cycle detection.
    {
        QVector<int> indeg(spec.nodes.size(), 0);
        for (const auto &e : std::as_const(spec.edges))
            ++indeg[e.second];
        QVector<int> queue;
        for (int i = 0; i < indeg.size(); ++i) {
            if (indeg[i] == 0)
                queue.append(i);
        }
        while (!queue.isEmpty()) {
            const int n = queue.takeFirst();
            spec.topoOrder.append(n);
            for (const auto &e : std::as_const(spec.edges)) {
                if (e.first == n && --indeg[e.second] == 0)
                    queue.append(e.second);
            }
        }
        if (spec.topoOrder.size() != spec.nodes.size())
            r.error(QStringLiteral("graph: há um ciclo entre os nós; o grafo de cada iteração deve ser acíclico."));
    }
    if (spec.topoOrder.size() == spec.nodes.size()) {
        for (int i = 0; i < spec.nodes.size(); ++i) {
            NodeSpec &n = spec.nodes[i];
            const bool writes = n.type == NodeType::Command || n.access == NodeAccess::Write;
            if (writes) {
                for (int j = 0; j < spec.nodes.size(); ++j) {
                    if (j != i && !spec.isAncestor(i, j) && !spec.isAncestor(j, i)) {
                        r.error(QStringLiteral("graph: \"%1\" altera o worktree e pode rodar junto com \"%2\"; "
                                               "ligue os dois por uma aresta.").arg(n.id, spec.nodes[j].id));
                    }
                }
            }
            if (!n.continueFrom.isEmpty()) {
                const int c = spec.nodeIndex(n.continueFrom);
                if (c < 0 || spec.nodes[c].type != NodeType::Agent) {
                    r.error(QStringLiteral("graph.nodes.%1.continue: \"%2\" não é um nó de agente.").arg(n.id, n.continueFrom));
                } else if (!spec.isAncestor(c, i)) {
                    r.error(QStringLiteral("graph.nodes.%1.continue: \"%2\" precisa ser ancestral deste nó.").arg(n.id, n.continueFrom));
                } else if (n.role.isEmpty()) {
                    // inherit the role (resolves continue chains)
                    int k = c;
                    while (spec.nodes[k].role.isEmpty() && !spec.nodes[k].continueFrom.isEmpty())
                        k = spec.nodeIndex(spec.nodes[k].continueFrom);
                    n.role = spec.nodes[k].role;
                }
            }
        }
    }

    // goal.verify.repair_turns (ADR-0014): the repair goes to the agent of a writing agent node.
    if (spec.verify && spec.verify->repairTurns > 0) {
        bool writer = false;
        for (const NodeSpec &n : std::as_const(spec.nodes))
            writer = writer || (n.type == NodeType::Agent && n.access == NodeAccess::Write && !n.role.isEmpty());
        if (!writer)
            r.error(QStringLiteral("goal.verify.repair_turns exige uma etapa de agente com escrita (access \"write\")."));
    }

    // --- loop ---
    const QJsonObject loop = r.object(o, "loop", "goal.json", false);
    r.unknownKeys(loop, { "stop_on_goal", "max_iterations", "max_hours", "attempt_timeout_s", "pause_s", "history_window" }, QStringLiteral("loop"));
    spec.stopOnGoal = r.boolean(loop, "stop_on_goal", "loop", true);
    spec.maxIterations = r.integer(loop, "max_iterations", "loop", 0, 0, 100000000);
    spec.maxHours = r.number(loop, "max_hours", "loop", 0.0, 0.0);
    spec.attemptTimeoutS = r.integer(loop, "attempt_timeout_s", "loop", 0, 0, 7 * 24 * 3600);
    spec.pauseS = r.integer(loop, "pause_s", "loop", 0, 0, 7 * 24 * 3600);
    spec.historyWindow = r.integer(loop, "history_window", "loop", 15, 0, 500);

    // --- monitor ---
    if (o.contains("monitor")) {
        const QJsonObject m = r.object(o, "monitor", "goal.json", false);
        r.unknownKeys(m, { "role", "every_minutes", "every_iterations", "allow_graph_patch" }, QStringLiteral("monitor"));
        spec.monitorRole = r.str(m, "role", "monitor", true);
        if (!spec.monitorRole.isEmpty() && !spec.roles.contains(spec.monitorRole))
            r.error(QStringLiteral("monitor.role: papel \"%1\" não existe em \"roles\".").arg(spec.monitorRole));
        spec.monitorEveryMinutes = r.integer(m, "every_minutes", "monitor", 30, 0, 7 * 24 * 60);
        spec.monitorEveryIterations = r.integer(m, "every_iterations", "monitor", 0, 0, 100000);
        spec.monitorAllowGraphPatch = r.boolean(m, "allow_graph_patch", "monitor", false);
        if (spec.monitorEveryMinutes == 0 && spec.monitorEveryIterations == 0)
            r.error(QStringLiteral("monitor: defina \"every_minutes\" ou \"every_iterations\" maior que zero."));
    }

    // --- resilience ---
    const QJsonObject res = r.object(o, "resilience", "goal.json", false);
    r.unknownKeys(res, { "turn_timeout_s", "node_retries", "session_max_turns", "backoff_s", "quota_cooldown_s",
                         "failure_cooldown_s", "max_warm_sessions", "salvage_on_timeout", "max_tool_calls" }, QStringLiteral("resilience"));
    spec.turnTimeoutS = r.integer(res, "turn_timeout_s", "resilience", 1800, 1, 7 * 24 * 3600);
    spec.nodeRetries = r.integer(res, "node_retries", "resilience", 2, 0, 100);
    spec.sessionMaxTurns = r.integer(res, "session_max_turns", "resilience", 20, 1, 100000);
    spec.quotaCooldownS = r.integer(res, "quota_cooldown_s", "resilience", 1800, 0, 7 * 24 * 3600);
    spec.failureCooldownS = r.integer(res, "failure_cooldown_s", "resilience", 120, 0, 7 * 24 * 3600);
    spec.maxWarmSessions = r.integer(res, "max_warm_sessions", "resilience", 8, 1, 256);
    spec.salvageOnTimeout = r.boolean(res, "salvage_on_timeout", "resilience", true);
    spec.maxToolCalls = r.integer(res, "max_tool_calls", "resilience", 0, 0, 1000);
    if (res.contains("backoff_s")) {
        spec.backoffS.clear();
        const QJsonArray b = res.value("backoff_s").toArray();
        for (const QJsonValue &v : b) {
            if (!v.isDouble() || v.toDouble() < 0)
                r.error(QStringLiteral("resilience.backoff_s deve ser uma lista de segundos ≥ 0."));
            else
                spec.backoffS.append(int(v.toDouble()));
        }
        if (spec.backoffS.isEmpty())
            spec.backoffS.append(0);
    }

    const QString perms = r.str(o, "permissions", "goal.json", false, QStringLiteral("allow"));
    if (perms == QLatin1String("allow"))
        spec.allowPermissions = true;
    else if (perms == QLatin1String("deny"))
        spec.allowPermissions = false;
    else
        r.error(QStringLiteral("permissions deve ser \"allow\" ou \"deny\"."));

    // --- workspace ---
    const QJsonObject ws = r.object(o, "workspace", "goal.json", false);
    r.unknownKeys(ws, { "base", "protected", "clean", "binary_files" }, QStringLiteral("workspace"));
    spec.baseRef = r.str(ws, "base", "workspace", false, QStringLiteral("HEAD"));
    if (ws.contains("protected")) {
        spec.protectedPaths = r.strings(ws, "protected", "workspace");
        if (!spec.protectedPaths.contains(QStringLiteral(".zabot/")))
            spec.protectedPaths.prepend(QStringLiteral(".zabot/"));
    }
    for (const QString &p : std::as_const(spec.protectedPaths)) {
        if (p.startsWith('/') || p.startsWith(':') || p.contains("..") || p.isEmpty()
            || QDir::cleanPath(p) == "." || p.contains(QChar::Null))
            r.error(QStringLiteral("workspace.protected: \"%1\" deve ser relativo à raiz do repositório.").arg(p));
    }
    spec.cleanUntracked = r.boolean(ws, "clean", "workspace", true);
    const QString binaryFiles = r.str(ws, "binary_files", "workspace", false, QStringLiteral("reject"));
    if (binaryFiles == QLatin1String("reject"))
        spec.rejectBinaryFiles = true;
    else if (binaryFiles == QLatin1String("allow"))
        spec.rejectBinaryFiles = false;
    else
        r.error(QStringLiteral("workspace.binary_files deve ser \"reject\" ou \"allow\"."));

    // --- sandbox ---
    const QJsonObject sb = r.object(o, "sandbox", "goal.json", false);
    r.unknownKeys(sb, { "mode", "hide_home", "agent_network", "command_network", "toolchains", "writable", "readable",
                        "allow_hosts", "fail_closed_network", "use_systemd_scope", "memory_max", "cpu_weight", "tasks_max" },
                  QStringLiteral("sandbox"));
    const QString sbMode = r.str(sb, "mode", "sandbox", false, QStringLiteral("auto"));
    if (sbMode == QLatin1String("auto"))
        spec.sandbox.mode = SandboxMode::Auto;
    else if (sbMode == QLatin1String("bwrap"))
        spec.sandbox.mode = SandboxMode::Bwrap;
    else if (sbMode == QLatin1String("none"))
        spec.sandbox.mode = SandboxMode::None;
    else
        r.error(QStringLiteral("sandbox.mode deve ser \"auto\", \"bwrap\" ou \"none\"."));
    spec.sandbox.hideHome = r.boolean(sb, "hide_home", "sandbox", true);
    spec.sandbox.agentNetwork = r.boolean(sb, "agent_network", "sandbox", true);
    spec.sandbox.commandNetwork = r.boolean(sb, "command_network", "sandbox", false);
    spec.sandbox.toolchains = r.boolean(sb, "toolchains", "sandbox", true);
    for (const QString &w : r.strings(sb, "writable", "sandbox"))
        spec.sandbox.writable << QDir::cleanPath(dir.absoluteFilePath(sandbox::expandHome(w)));
    for (const QString &rd : r.strings(sb, "readable", "sandbox"))
        spec.sandbox.readable << QDir::cleanPath(dir.absoluteFilePath(sandbox::expandHome(rd)));
    for (const QString &h : r.strings(sb, "allow_hosts", "sandbox"))
        spec.sandbox.allowHosts << h.trimmed();
    spec.sandbox.failClosedNetwork = r.boolean(sb, "fail_closed_network", "sandbox", false);
    spec.sandbox.useSystemdScope = r.boolean(sb, "use_systemd_scope", "sandbox", true);
    spec.sandbox.memoryMax = r.str(sb, "memory_max", "sandbox", false, QString());
    if (sb.contains(QLatin1String("cpu_weight")))
        spec.sandbox.cpuWeight = qMax(0, sb.value(QLatin1String("cpu_weight")).toInt());
    if (sb.contains(QLatin1String("tasks_max")))
        spec.sandbox.tasksMax = qMax(0, sb.value(QLatin1String("tasks_max")).toInt());
    if (spec.sandbox.mode == SandboxMode::Bwrap && !sandbox::available())
        r.error(QStringLiteral("sandbox.mode é \"bwrap\", mas o bwrap (bubblewrap) não está instalado."));

    if (errors->isEmpty() && spec.adaptive && !swarm::configure(spec))
        r.error(QStringLiteral("graph.adaptive exige uma faixa, sandbox ativo, métrica por comando, verificação, "
                               "1/3/7 analistas → autor → 1/1/2 revisores → continuação do autor, sessões suficientes "
                               "para a equipe e ao menos dois turnos por sessão. Não permite mudanças no grafo."));
    if (!errors->isEmpty())
        return std::nullopt;
    return spec;
}

bool validateGoalGraph(GoalSpec *spec, QStringList *errors)
{
    if (!spec || !errors)
        return false;
    const int before = errors->size();
    if (spec->nodes.isEmpty() || spec->nodes.size() > 16) {
        errors->append(QStringLiteral("graph.nodes deve conter entre 1 e 16 nós."));
        return false;
    }
    QSet<QString> seen;
    for (const NodeSpec &n : std::as_const(spec->nodes)) {
        if (n.id.isEmpty() || seen.contains(n.id)) {
            errors->append(QStringLiteral("graph.nodes: id vazio ou duplicado \"%1\".").arg(n.id));
            return false;
        }
        seen.insert(n.id);
        if (n.type == NodeType::Agent && !n.role.isEmpty() && !spec->roles.contains(n.role))
            errors->append(QStringLiteral("graph.nodes.%1: papel desconhecido \"%2\".").arg(n.id, n.role));
        if (n.type == NodeType::Agent && n.role.isEmpty() && n.continueFrom.isEmpty())
            errors->append(QStringLiteral("graph.nodes.%1: exige role ou continue.").arg(n.id));
    }
    spec->preds.fill({}, spec->nodes.size());
    QVector<QPair<int, int>> cleanEdges;
    for (const auto &e : std::as_const(spec->edges)) {
        if (e.first < 0 || e.first >= spec->nodes.size() || e.second < 0 || e.second >= spec->nodes.size()) {
            errors->append(QStringLiteral("graph.edges: índice de nó inválido."));
            continue;
        }
        if (e.first == e.second) {
            errors->append(QStringLiteral("graph.edges: aresta de um nó para ele mesmo."));
            continue;
        }
        if (!spec->preds[e.second].contains(e.first)) {
            spec->preds[e.second].append(e.first);
            cleanEdges.append(e);
        }
    }
    spec->edges = cleanEdges;
    spec->topoOrder.clear();
    QVector<int> indeg(spec->nodes.size(), 0);
    for (const auto &e : std::as_const(spec->edges))
        ++indeg[e.second];
    QVector<int> queue;
    for (int i = 0; i < indeg.size(); ++i) {
        if (indeg[i] == 0)
            queue.append(i);
    }
    while (!queue.isEmpty()) {
        const int n = queue.takeFirst();
        spec->topoOrder.append(n);
        for (const auto &e : std::as_const(spec->edges)) {
            if (e.first == n && --indeg[e.second] == 0)
                queue.append(e.second);
        }
    }
    if (spec->topoOrder.size() != spec->nodes.size()) {
        errors->append(QStringLiteral("graph: há um ciclo entre os nós."));
        return false;
    }
    for (int i = 0; i < spec->nodes.size(); ++i) {
        NodeSpec &n = spec->nodes[i];
        const bool writes = n.type == NodeType::Command || n.access == NodeAccess::Write;
        if (writes) {
            for (int j = 0; j < spec->nodes.size(); ++j) {
                if (j != i && !spec->isAncestor(i, j) && !spec->isAncestor(j, i)) {
                    errors->append(QStringLiteral("graph: \"%1\" altera o worktree e pode rodar junto com \"%2\".")
                                           .arg(n.id, spec->nodes[j].id));
                }
            }
        }
        if (!n.continueFrom.isEmpty()) {
            const int c = spec->nodeIndex(n.continueFrom);
            if (c < 0 || spec->nodes[c].type != NodeType::Agent)
                errors->append(QStringLiteral("graph.nodes.%1.continue: \"%2\" não é um nó de agente.").arg(n.id, n.continueFrom));
            else if (!spec->isAncestor(c, i))
                errors->append(QStringLiteral("graph.nodes.%1.continue: \"%2\" precisa ser ancestral deste nó.").arg(n.id, n.continueFrom));
            else if (n.role.isEmpty()) {
                int k = c;
                while (spec->nodes[k].role.isEmpty() && !spec->nodes[k].continueFrom.isEmpty())
                    k = spec->nodeIndex(spec->nodes[k].continueFrom);
                n.role = spec->nodes[k].role;
            }
        }
    }
    if (spec->verify && spec->verify->repairTurns > 0) {
        bool writer = false;
        for (const NodeSpec &n : std::as_const(spec->nodes))
            writer = writer || (n.type == NodeType::Agent && n.access == NodeAccess::Write && !n.role.isEmpty());
        if (!writer)
            errors->append(QStringLiteral("goal.verify.repair_turns exige uma etapa de agente com escrita."));
    }
    return errors->size() == before;
}

} // namespace zabot::goals
