#pragma once

#include "../goals/GoalSpec.h"
#include "../router/AgentRouter.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace zabot::orchestrator {

struct RsiConfig {
    bool enabled = false;
    double minDelta = 0.0;
    int samples = 1;
    goals::MetricSpec::Aggregate aggregate = goals::MetricSpec::Aggregate::Median;
    int confirmSamples = 0;
    bool baselineRequired = true;
    bool stopOnGoal = true;
    int maxWaves = 0;           // 0 = unlimited (until goal_met, max_hours, or stop)
    int sessionMaxTurns = 8;    // renew orchestrator session every N waves to keep context crisp
    int stallThreshold = 3;     // emit rsi_stalled & pivot/escalate at stallThreshold * 2^k waves without improvement
    QStringList protectedPaths{ QStringLiteral(".zabot/") };
    bool rejectBinaryFiles = true;
    bool serializeMetrics = true; // run metric commands one at a time so CPU-timed benchmarks do not contend
    bool warmSlots = true;        // reuse running ACP processes across waves via session/new on disposable slots
    QString selectionMode = QStringLiteral("best_candidate"); // "best_candidate" | "wave_integrate"
    int pauseS = 0;             // optional pause between waves (0 = immediate, event-driven QTimer)
    int workerMaxToolCalls = 20; // step budget for RSI writing workers (0 = unlimited)
    int softTimeoutS = 120;     // soft cap for RSI worker turns (0 = use limits.turn_timeout_s as is)
};

struct OrchestratorConfig {
    QString configPath;
    QString configDir;
    QString name = QStringLiteral("orchestrator-run");
    QString projectPath;             // absolute
    QString goal;                    // may be overridden by CLI --goal or ACP prompt
    QString instructionsPath;        // optional markdown file
    QString baseRef = QStringLiteral("HEAD");

    QList<router::ProfileEntry> profiles;
    QHash<QString, QStringList> roleOrder;
    QHash<QString, router::Strategy> roleStrategy;
    QString orchestratorRole = QStringLiteral("orchestrator");
    bool fromPool = false;

    int maxConcurrent = 3;
    int maxTasks = 32;               // 0 = unlimited (allowed in RSI mode)
    int maxDepth = 3;
    int maxOrchestratorTurns = 24;   // 0 = unlimited (allowed in RSI mode)
    double maxHours = 0.0;           // 0 = no limit
    int waveTimeoutS = 0;
    int turnTimeoutS = 900;
    int maxToolCalls = 0;            // 0 = unlimited (ADR-0015 step budget)
    int verifyRetries = 2;
    int verifyTimeoutS = 600;
    int maxWarmSessions = 6;
    int idleTtlS = 600;
    bool autoIntegrate = true;
    bool allowPermissions = true;
    bool diversityForReview = true;

    // Benchmark-driven Auto routing and economic cascade (ADR-0017).
    bool autoEnabled = false;
    router::AutoConfig autoConfig;
    QString autoCatalogPath;
    QHash<QString, router::BillingInfo> billingOverrides;

    QString verifyCommand;
    QString metricCommand;
    QString metricPattern;
    goals::Direction metricDirection = goals::Direction::Minimize;
    std::optional<double> metricTarget;
    int metricTimeoutS = 600;

    RsiConfig rsi;

    goals::SandboxSpec sandbox;
    bool sandboxEnabled() const;

    // Parses a single shorthand pool entry:
    //   "opencode-go/deepseek-v4.1-flash[@effort][#max_concurrent]"
    //   "opencode/deepseek-v4.1-flash-free[@effort][#max_concurrent]"
    //   "provider:model[@effort][#max_concurrent]"
    // Resolves CLI launch command/args automatically via accounts::launchFor().
    static bool parsePoolSpec(const QString &spec, router::ProfileEntry *out, QString *error,
                              const QStringList &defaultRoles = {}, int defaultMaxConcurrent = 0);
};

// Loads and validates an orchestrator config from a JSON object. Errors are in PT-BR (INV-13).
std::optional<OrchestratorConfig> loadOrchestratorConfigFromJson(const QJsonObject &o,
                                                                 const QString &configDir,
                                                                 const QString &configPath,
                                                                 QStringList *errors);

// Loads and validates an orchestrator JSON config file. Errors are in PT-BR (INV-13).
std::optional<OrchestratorConfig> loadOrchestratorConfig(const QString &path, QStringList *errors);

// Builds a minimal default config from the project folder and available CLIs on PATH
// (only free/local defaults; never silently selects paid models).
OrchestratorConfig defaultOrchestratorConfig(const QString &projectPath, const QString &goal);

} // namespace zabot::orchestrator
