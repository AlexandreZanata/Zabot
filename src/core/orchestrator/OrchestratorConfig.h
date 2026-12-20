#pragma once

#include "../goals/GoalSpec.h"
#include "../router/AgentRouter.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace zabot::orchestrator {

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

    int maxConcurrent = 3;
    int maxTasks = 32;
    int maxDepth = 3;
    int maxOrchestratorTurns = 24;
    double maxHours = 0.0;           // 0 = no limit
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

    goals::SandboxSpec sandbox;
    bool sandboxEnabled() const;
};

// Loads and validates an orchestrator JSON config file. Errors are in PT-BR (INV-13).
std::optional<OrchestratorConfig> loadOrchestratorConfig(const QString &path, QStringList *errors);

// Builds a minimal default config from the project folder and available CLIs on PATH
// (only free/local defaults; never silently selects paid models).
OrchestratorConfig defaultOrchestratorConfig(const QString &projectPath, const QString &goal);

} // namespace zabot::orchestrator
