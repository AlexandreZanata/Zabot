#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

namespace zabot::goals {

// Native agent profile: how to launch the ACP CLI and with which model.
struct AgentProfile {
    QString id;          // key in "agents"
    QString agent;       // catalog id (claude-code, codex, gemini…)
    QString model;
    QString effort;
    QString mode;
    QMap<QString, QString> options; // other session options of the agent, set after the model and the effort
    QString command;     // executable that speaks ACP over stdio
    QStringList args;
    QMap<QString, QString> env;
    QString accountDir;  // becomes CLAUDE_CONFIG_DIR, CODEX_HOME… depending on the agent
    QStringList sandboxWritable;  // in addition to the agent's defaults (Sandbox.h)
    QStringList sandboxReadable;
};

enum class SandboxMode { Auto, Bwrap, None };

struct SandboxSpec {
    SandboxMode mode = SandboxMode::Auto;
    bool hideHome = true;
    bool agentNetwork = true;    // agents talk to the model provider
    bool commandNetwork = false; // metric, verify and command nodes run without network
    bool toolchains = true;      // home toolchains (pyenv, nvm, cargo…) visible read-only
    QStringList writable;
    QStringList readable;
    // Enterprise kernel hardening / proxy / cgroup limits (ADR-0003, ADR-0020).
    QStringList allowHosts;
    bool failClosedNetwork = false;
    bool useSystemdScope = true;
    QString memoryMax;
    int cpuWeight = 0;
    int tasksMax = 0;
};

enum class AssignStrategy { Rotate, Spread, Failover };

struct RoleSpec {
    QString id;
    QStringList agents;  // AgentProfile ids, in order of preference
    AssignStrategy assign = AssignStrategy::Rotate;
};

enum class NodeType { Agent, Command };
enum class NodeAccess { Read, Write };
enum class OnFail { Discard, Continue };

struct NodeSpec {
    QString id;
    NodeType type = NodeType::Agent;
    // agent
    QString role;
    NodeAccess access = NodeAccess::Write;
    QString task;
    QString continueFrom;  // reuses the session of an ancestor node
    // command
    QString command;
    OnFail onFail = OnFail::Discard;
    int timeoutS = 0;      // 0 = default (turn_timeout_s, or 600 for commands)
};

enum class Direction { Minimize, Maximize };

struct MetricSpec {
    QString command;       // shell command; or
    QString judgeRole;     // role of a judge agent that returns {"score": n}
    QString rubric;
    QString pattern;       // regex with one group; the last match wins
    Direction direction = Direction::Minimize;
    std::optional<double> target;
    double minDelta = 0.0;
    int timeoutS = 900;
    bool baselineRequired = true;  // "baseline": "required" | "optional"
    int samples = 1;               // runs of the metric command per measurement
    enum class Aggregate { Median, Min, Max, Mean } aggregate = Aggregate::Median;
    int confirmSamples = 0;        // fresh runs that must confirm a candidate that meets the target (0 = off)
    bool paired = false;           // compare a candidate only with a reference measured on its own seeds (ADR-0013)
};

struct VerifySpec {
    QString command;
    int timeoutS = 1800;
    int repairTurns = 0;  // agent turns that may repair a candidate that improves but fails verification (ADR-0014)
};

struct GoalSpec {
    QString specPath;      // absolute path of goal.json
    QString specDir;
    QByteArray specHash;   // sha256 of the file
    QJsonObject raw;

    QString name;
    QString instructionsPath;  // absolute
    QString projectPath;       // absolute (may be a subdirectory of the repository)

    QString goalDescription;
    MetricSpec metric;
    std::optional<VerifySpec> verify;

    QHash<QString, AgentProfile> agents;
    QHash<QString, RoleSpec> roles;

    // Indices inferred from the validated fork/join graph. No node is added at run time.
    bool adaptive = false;
    int author = -1;
    int integration = -1;
    QVector<int> analysts;
    QVector<int> reviewers;
    int lanes = 1;
    QVector<NodeSpec> nodes;
    QVector<QPair<int, int>> edges;  // indices into nodes
    QVector<QVector<int>> preds;     // direct predecessors of each node
    QVector<int> topoOrder;

    bool stopOnGoal = true;
    int maxIterations = 0;   // 0 = no limit
    double maxHours = 0;     // 0 = no limit
    int attemptTimeoutS = 0;
    int pauseS = 0;
    int historyWindow = 15;

    QString monitorRole;     // empty = no monitor agent
    int monitorEveryMinutes = 0;
    int monitorEveryIterations = 0;
    bool monitorAllowGraphPatch = false;  // ADR-0015: monitor may propose validated DAG patches

    int turnTimeoutS = 1800;
    bool salvageOnTimeout = true;  // a writing node that times out is measured instead of failing the lane
    int maxToolCalls = 0;          // ADR-0015: step budget per turn (0 = unlimited)
    int nodeRetries = 2;
    int sessionMaxTurns = 20;
    QList<int> backoffS{ 15, 60, 300, 900 };
    int quotaCooldownS = 1800;
    int failureCooldownS = 120;
    int maxWarmSessions = 8;

    bool allowPermissions = true;  // "permissions": "allow" | "deny"

    QString baseRef = QStringLiteral("HEAD");
    QStringList protectedPaths{ QStringLiteral(".zabot/") };
    bool cleanUntracked = true;
    bool rejectBinaryFiles = true;  // "binary_files": "reject" | "allow"

    SandboxSpec sandbox;
    // bwrap when the mode is auto/bwrap and it is available; otherwise, no sandbox.
    bool sandboxEnabled() const;

    int nodeIndex(const QString &id) const;
    bool isAncestor(int ancestor, int node) const;
    QString directionLabel() const;
    QString metricLabel() const;
};

// Reads and validates a goal.json. On error, returns std::nullopt and fills errors (PT-BR).
std::optional<GoalSpec> loadGoalSpec(const QString &path, QStringList *errors);

// Validates and recomputes predecessors/topological order for a DAG (shared with monitor graph_patch).
bool validateGoalGraph(GoalSpec *spec, QStringList *errors);

const char *assignName(AssignStrategy a);

} // namespace zabot::goals
