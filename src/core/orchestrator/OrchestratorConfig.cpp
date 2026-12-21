#include "OrchestratorConfig.h"

#include "../goals/Sandbox.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>

namespace zabot::orchestrator {

bool OrchestratorConfig::sandboxEnabled() const
{
    return sandbox.mode != goals::SandboxMode::None && goals::sandbox::available();
}

std::optional<OrchestratorConfig> loadOrchestratorConfig(const QString &path, QStringList *errors)
{
    QStringList localErrors;
    QStringList *errs = errors ? errors : &localErrors;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        errs->append(QStringLiteral("Não foi possível ler %1: %2").arg(path, f.errorString()));
        return std::nullopt;
    }
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        errs->append(QStringLiteral("JSON inválido em %1: %2").arg(path, pe.errorString()));
        return std::nullopt;
    }

    const QJsonObject o = doc.object();
    const QFileInfo fi(path);
    OrchestratorConfig cfg;
    cfg.configPath = fi.absoluteFilePath();
    cfg.configDir = fi.absolutePath();
    cfg.name = o.value("name").toString(QStringLiteral("orchestrator-run")).trimmed();
    cfg.goal = o.value("goal").toString().trimmed();
    cfg.baseRef = o.value("base_ref").toString(QStringLiteral("HEAD")).trimmed();

    const QString projRel = o.value("project").toString(QStringLiteral("."));
    cfg.projectPath = QDir::cleanPath(QFileInfo(projRel).isAbsolute() ? projRel : (cfg.configDir + QLatin1Char('/') + projRel));
    if (!QFileInfo(cfg.projectPath).isDir())
        errs->append(QStringLiteral("Diretório de projeto inexistente: %1").arg(cfg.projectPath));

    const QString instr = o.value("instructions").toString().trimmed();
    if (!instr.isEmpty()) {
        cfg.instructionsPath = QDir::cleanPath(QFileInfo(instr).isAbsolute() ? instr : (cfg.configDir + QLatin1Char('/') + instr));
        if (!QFileInfo::exists(cfg.instructionsPath))
            errs->append(QStringLiteral("Arquivo de instruções não encontrado: %1").arg(cfg.instructionsPath));
    }

    const QJsonObject agents = o.value("agents").toObject();
    if (agents.isEmpty()) {
        errs->append(QStringLiteral("\"agents\" deve declarar ao menos um perfil de agente nativo."));
    } else {
        for (auto it = agents.begin(); it != agents.end(); ++it) {
            if (!it.value().isObject()) {
                errs->append(QStringLiteral("agents.%1 deve ser objeto.").arg(it.key()));
                continue;
            }
            const QJsonObject ao = it.value().toObject();
            router::ProfileEntry e;
            e.profile.id = it.key();
            e.profile.agent = ao.value("agent").toString().trimmed();
            e.profile.model = ao.value("model").toString().trimmed();
            e.profile.effort = ao.value("effort").toString().trimmed();
            e.profile.mode = ao.value("mode").toString().trimmed();
            e.profile.command = ao.value("command").toString().trimmed();
            if (e.profile.agent.isEmpty() || e.profile.command.isEmpty()) {
                errs->append(QStringLiteral("agents.%1 exige \"agent\" e \"command\".").arg(it.key()));
                continue;
            }
            for (const QJsonValue &av : ao.value("args").toArray())
                e.profile.args << av.toString();
            const QJsonObject envObj = ao.value("env").toObject();
            for (auto eit = envObj.begin(); eit != envObj.end(); ++eit)
                e.profile.env.insert(eit.key(), eit.value().toString());
            const QString acc = ao.value("account_dir").toString().trimmed();
            if (!acc.isEmpty())
                e.profile.accountDir = goals::sandbox::expandHome(acc);
            for (const QJsonValue &w : ao.value("sandbox_writable").toArray())
                e.profile.sandboxWritable << goals::sandbox::expandHome(w.toString());
            for (const QJsonValue &r : ao.value("sandbox_readable").toArray())
                e.profile.sandboxReadable << goals::sandbox::expandHome(r.toString());
            e.maxConcurrent = qMax(0, ao.value("max_concurrent").toInt(2));
            e.enabled = ao.value("enabled").toBool(true);
            if (ao.value("billing").isObject())
                cfg.billingOverrides.insert(it.key(), router::BillingInfo::fromJson(ao.value("billing").toObject()));
            cfg.profiles.append(e);
        }
    }

    const QJsonObject roles = o.value("roles").toObject();
    for (auto it = roles.begin(); it != roles.end(); ++it) {
        if (!it.value().isObject())
            continue;
        const QJsonObject ro = it.value().toObject();
        QStringList list;
        for (const QJsonValue &av : ro.value("agents").toArray()) {
            const QString aid = av.toString();
            bool found = false;
            for (const router::ProfileEntry &pe2 : cfg.profiles) {
                if (pe2.profile.id == aid) {
                    found = true;
                    break;
                }
            }
            if (!found)
                errs->append(QStringLiteral("roles.%1 referencia agente desconhecido \"%2\".").arg(it.key(), aid));
            else
                list << aid;
        }
        cfg.roleOrder.insert(it.key(), list);
        cfg.roleStrategy.insert(it.key(), router::parseStrategy(ro.value("assign").toString(QStringLiteral("rotate"))));
    }
    cfg.orchestratorRole = o.value("orchestrator_role").toString(QStringLiteral("orchestrator"));
    if (!cfg.roleOrder.contains(cfg.orchestratorRole) && !cfg.profiles.isEmpty()) {
        cfg.roleOrder.insert(cfg.orchestratorRole, { cfg.profiles.first().profile.id });
        cfg.roleStrategy.insert(cfg.orchestratorRole, router::Strategy::Failover);
    }

    const QJsonObject lim = o.value("limits").toObject();
    cfg.maxConcurrent = qBound(1, lim.value("max_concurrent").toInt(3), 16);
    cfg.maxTasks = qBound(1, lim.value("max_tasks").toInt(32), 256);
    cfg.maxDepth = qBound(0, lim.value("max_depth").toInt(3), 3);
    cfg.maxOrchestratorTurns = qBound(1, lim.value("max_orchestrator_turns").toInt(24), 200);
    cfg.maxHours = qMax(0.0, lim.value("max_hours").toDouble(0.0));
    cfg.turnTimeoutS = qMax(10, lim.value("turn_timeout_s").toInt(900));
    cfg.maxToolCalls = qBound(0, lim.value("max_tool_calls").toInt(0), 1000);
    cfg.maxWarmSessions = qBound(1, lim.value("max_warm_sessions").toInt(6), 32);
    cfg.idleTtlS = qMax(0, lim.value("idle_ttl_s").toInt(600));
    cfg.autoIntegrate = o.value("auto_integrate").toBool(true);
    cfg.diversityForReview = o.value("diversity_for_review").toBool(true);
    cfg.allowPermissions = o.value("permissions").toString(QStringLiteral("allow")) != QLatin1String("deny");

    const QJsonObject autoObj = o.value("auto").toObject();
    if (!autoObj.isEmpty()) {
        cfg.autoEnabled = autoObj.value("enabled").toBool(true);
        cfg.autoConfig.profile = router::parseAutoProfile(autoObj.value("profile").toString(QStringLiteral("value")));
        for (const QJsonValue &av : autoObj.value("allow_models").toArray()) {
            const QString s = av.toString().trimmed();
            if (!s.isEmpty())
                cfg.autoConfig.allowedModels << s;
        }
        cfg.autoConfig.considerEffort = autoObj.value("consider_effort").toBool(true);
        cfg.autoConfig.harmonizeBenchmarks = autoObj.value("harmonize_benchmarks").toBool(true);
        for (const QJsonValue &ev : autoObj.value("allowed_efforts").toArray()) {
            const QString s = ev.toString().trimmed().toLower();
            if (!s.isEmpty())
                cfg.autoConfig.allowedEfforts << s;
        }
        const bool defaultCascade = (cfg.autoConfig.profile == router::AutoProfile::FreeFirst
                                     || cfg.autoConfig.profile == router::AutoProfile::Value
                                     || cfg.autoConfig.profile == router::AutoProfile::BudgetGuard);
        cfg.autoConfig.cascade = autoObj.value("cascade").toBool(defaultCascade);
        cfg.autoConfig.cascadeMaxSteps = qBound(0, autoObj.value("cascade_max_steps").toInt(2), 5);
        if (autoObj.contains("min_quality") && autoObj.value("min_quality").isDouble())
            cfg.autoConfig.minQuality = qBound(0.0, autoObj.value("min_quality").toDouble(), 1.0);
        const QString cat = autoObj.value("catalog_path").toString().trimmed();
        if (!cat.isEmpty())
            cfg.autoCatalogPath = QDir::cleanPath(QFileInfo(cat).isAbsolute() ? cat : (cfg.configDir + QLatin1Char('/') + cat));
        if (cfg.autoEnabled) {
            // Default all roles to Auto unless caller explicitly gave another strategy.
            for (auto it = roles.begin(); it != roles.end(); ++it) {
                if (!it.value().toObject().contains("assign"))
                    cfg.roleStrategy.insert(it.key(), router::Strategy::Auto);
            }
            if (!cfg.roleOrder.contains(cfg.orchestratorRole) || !roles.value(cfg.orchestratorRole).toObject().contains("assign"))
                cfg.roleStrategy.insert(cfg.orchestratorRole, router::Strategy::Auto);
        }
    }

    const QJsonObject ver = o.value("verify").toObject();
    if (!ver.isEmpty()) {
        cfg.verifyCommand = ver.value("command").toString().trimmed();
        cfg.verifyTimeoutS = qMax(1, ver.value("timeout_s").toInt(600));
        cfg.verifyRetries = qBound(0, ver.value("retries").toInt(2), 5);
    }

    const QJsonObject met = o.value("metric").toObject();
    if (!met.isEmpty()) {
        cfg.metricCommand = met.value("command").toString().trimmed();
        cfg.metricPattern = met.value("pattern").toString().trimmed();
        cfg.metricDirection = met.value("direction").toString(QStringLiteral("minimize")) == QLatin1String("maximize")
                ? goals::Direction::Maximize
                : goals::Direction::Minimize;
        if (met.contains("target") && met.value("target").isDouble())
            cfg.metricTarget = met.value("target").toDouble();
        cfg.metricTimeoutS = qMax(1, met.value("timeout_s").toInt(600));
        if (!cfg.metricCommand.isEmpty() && cfg.metricPattern.isEmpty())
            errs->append(QStringLiteral("metric.pattern é obrigatório quando metric.command é usado."));
        if (!cfg.metricPattern.isEmpty()) {
            const QRegularExpression re(cfg.metricPattern);
            if (!re.isValid() || re.captureCount() < 1)
                errs->append(QStringLiteral("metric.pattern deve ser regex válida com pelo menos 1 grupo de captura."));
        }
    }

    const QJsonObject sb = o.value("sandbox").toObject();
    if (!sb.isEmpty()) {
        const QString mode = sb.value("mode").toString(QStringLiteral("auto"));
        if (mode == QLatin1String("auto")) cfg.sandbox.mode = goals::SandboxMode::Auto;
        else if (mode == QLatin1String("bwrap")) cfg.sandbox.mode = goals::SandboxMode::Bwrap;
        else if (mode == QLatin1String("none")) cfg.sandbox.mode = goals::SandboxMode::None;
        else errs->append(QStringLiteral("sandbox.mode inválido: %1").arg(mode));
        cfg.sandbox.hideHome = sb.value("hide_home").toBool(true);
        cfg.sandbox.agentNetwork = sb.value("agent_network").toBool(true);
        cfg.sandbox.commandNetwork = sb.value("command_network").toBool(false);
        cfg.sandbox.toolchains = sb.value("toolchains").toBool(true);
        for (const QJsonValue &w : sb.value("writable").toArray())
            cfg.sandbox.writable << goals::sandbox::expandHome(w.toString());
        for (const QJsonValue &r : sb.value("readable").toArray())
            cfg.sandbox.readable << goals::sandbox::expandHome(r.toString());
        for (const QJsonValue &h : sb.value("allow_hosts").toArray())
            cfg.sandbox.allowHosts << h.toString().trimmed();
        cfg.sandbox.failClosedNetwork = sb.value("fail_closed_network").toBool(false);
        cfg.sandbox.useSystemdScope = sb.value("use_systemd_scope").toBool(true);
        cfg.sandbox.memoryMax = sb.value("memory_max").toString();
        cfg.sandbox.cpuWeight = qMax(0, sb.value("cpu_weight").toInt(0));
        cfg.sandbox.tasksMax = qMax(0, sb.value("tasks_max").toInt(0));
    }

    if (!errs->isEmpty())
        return std::nullopt;
    return cfg;
}

OrchestratorConfig defaultOrchestratorConfig(const QString &projectPath, const QString &goal)
{
    OrchestratorConfig cfg;
    cfg.projectPath = QFileInfo(projectPath).absoluteFilePath();
    cfg.goal = goal;

    // Auto-detect OpenCode if present; uses free tier default rather than silently spending paid quota.
    if (!QStandardPaths::findExecutable(QStringLiteral("opencode")).isEmpty()) {
        router::ProfileEntry e;
        e.profile.id = QStringLiteral("opencode-free");
        e.profile.agent = QStringLiteral("opencode");
        e.profile.command = QStringLiteral("opencode");
        e.profile.args = { QStringLiteral("acp") };
        e.profile.model = QStringLiteral("opencode/deepseek-v4.1-flash-free");
        cfg.profiles.append(e);
        for (const QString &role : { QStringLiteral("orchestrator"), QStringLiteral("implement"),
                                     QStringLiteral("review"), QStringLiteral("test"),
                                     QStringLiteral("research"), QStringLiteral("integrate") }) {
            cfg.roleOrder.insert(role, { e.profile.id });
            cfg.roleStrategy.insert(role, router::Strategy::Rotate);
        }
    }
    return cfg;
}

} // namespace zabot::orchestrator
