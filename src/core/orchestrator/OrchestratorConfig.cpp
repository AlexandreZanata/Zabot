#include "OrchestratorConfig.h"

#include "../accounts/AgentLaunch.h"
#include "../goals/Sandbox.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>

namespace zabot::orchestrator {

namespace {

QString slugId(const QString &raw)
{
    QString out = raw.toLower();
    out.replace(QRegularExpression(QStringLiteral("[^a-z0-9-]+")), QStringLiteral("-"));
    out.replace(QRegularExpression(QStringLiteral("-+")), QStringLiteral("-"));
    while (out.startsWith(QLatin1Char('-'))) out.remove(0, 1);
    while (out.endsWith(QLatin1Char('-'))) out.chop(1);
    return out.isEmpty() ? QStringLiteral("agent") : out.left(64);
}

QString uniqueProfileId(const QString &base, const QSet<QString> &existing)
{
    QString cand = slugId(base);
    if (!existing.contains(cand))
        return cand;
    for (int i = 2; i < 1000; ++i) {
        const QString next = QStringLiteral("%1-%2").arg(cand).arg(i);
        if (!existing.contains(next))
            return next;
    }
    return cand + QStringLiteral("-x");
}

bool applyAutoLaunch(router::ProfileEntry &entry, QString *error)
{
    if (!entry.profile.command.isEmpty())
        return true;
    const accounts::AgentLaunch launch = accounts::launchFor(entry.profile.agent);
    if (!launch.available()) {
        if (error) {
            *error = QStringLiteral("CLI ACP não encontrado para o provedor \"%1\". Instale o CLI correspondente ou informe \"command\" explicitamente.")
                             .arg(entry.profile.agent);
        }
        return false;
    }
    entry.profile.command = launch.program;
    entry.profile.args = launch.args;
    for (auto it = launch.env.cbegin(); it != launch.env.cend(); ++it) {
        if (!entry.profile.env.contains(it.key()))
            entry.profile.env.insert(it.key(), it.value());
    }
    for (const QString &r : launch.readable) {
        if (!entry.profile.sandboxReadable.contains(r))
            entry.profile.sandboxReadable << r;
    }
    return true;
}

goals::MetricSpec::Aggregate parseAggregate(const QString &raw)
{
    const QString s = raw.trimmed().toLower();
    if (s == QLatin1String("min")) return goals::MetricSpec::Aggregate::Min;
    if (s == QLatin1String("max")) return goals::MetricSpec::Aggregate::Max;
    if (s == QLatin1String("mean") || s == QLatin1String("avg")) return goals::MetricSpec::Aggregate::Mean;
    return goals::MetricSpec::Aggregate::Median;
}

const QStringList &standardPoolRoles()
{
    static const QStringList kRoles{
        QStringLiteral("orchestrator"), QStringLiteral("implement"), QStringLiteral("heavy"),
        QStringLiteral("algorithm"), QStringLiteral("repair"), QStringLiteral("test"),
        QStringLiteral("review"), QStringLiteral("research"), QStringLiteral("integrate")
    };
    return kRoles;
}

} // namespace

bool OrchestratorConfig::sandboxEnabled() const
{
    return sandbox.mode != goals::SandboxMode::None && goals::sandbox::available();
}

bool OrchestratorConfig::parsePoolSpec(const QString &spec, router::ProfileEntry *out, QString *error,
                                       const QStringList &defaultRoles, int defaultMaxConcurrent)
{
    if (!out)
        return false;
    QString raw = spec.trimmed();
    if (raw.isEmpty()) {
        if (error) *error = QStringLiteral("Entrada de pool vazia.");
        return false;
    }

    router::ProfileEntry e;
    e.roles = defaultRoles;
    e.maxConcurrent = defaultMaxConcurrent;
    e.enabled = true;

    // Optional trailing #max_concurrent
    const int hashPos = raw.lastIndexOf(QLatin1Char('#'));
    if (hashPos > 0) {
        bool ok = false;
        const int mc = raw.mid(hashPos + 1).trimmed().toInt(&ok);
        if (!ok || mc < 0) {
            if (error) *error = QStringLiteral("Valor inválido de concorrência em \"%1\" (use #N com N >= 0).").arg(spec);
            return false;
        }
        e.maxConcurrent = mc;
        raw = raw.left(hashPos).trimmed();
    }

    // Optional trailing @effort
    const int atPos = raw.lastIndexOf(QLatin1Char('@'));
    if (atPos > 0) {
        e.profile.effort = raw.mid(atPos + 1).trimmed().toLower();
        raw = raw.left(atPos).trimmed();
    } else {
        e.profile.effort = QStringLiteral("auto");
    }

    // Parse provider and model
    const int colonPos = raw.indexOf(QLatin1Char(':'));
    if (colonPos > 0) {
        e.profile.agent = raw.left(colonPos).trimmed().toLower();
        e.profile.model = raw.mid(colonPos + 1).trimmed();
    } else if (raw.startsWith(QLatin1String("opencode-go/"), Qt::CaseInsensitive)) {
        e.profile.agent = QStringLiteral("opencode-go");
        e.profile.model = raw;
    } else if (raw.startsWith(QLatin1String("opencode/"), Qt::CaseInsensitive)) {
        e.profile.agent = QStringLiteral("opencode");
        e.profile.model = raw;
    } else if (raw.contains(QLatin1Char('/'))) {
        const QString prefix = raw.section(QLatin1Char('/'), 0, 0).trimmed().toLower();
        e.profile.agent = prefix;
        e.profile.model = raw;
    } else {
        if (error) {
            *error = QStringLiteral("Formato inválido em pool: \"%1\" (use provedor:modelo ou opencode-go/modelo).").arg(spec);
        }
        return false;
    }

    if (e.profile.agent == QLatin1String("claude"))
        e.profile.agent = QStringLiteral("claude-code");
    if (e.profile.agent.isEmpty() || e.profile.model.isEmpty()) {
        if (error) *error = QStringLiteral("Entrada de pool incompleta: \"%1\".").arg(spec);
        return false;
    }

    QString baseId = e.profile.model;
    if (!baseId.startsWith(e.profile.agent, Qt::CaseInsensitive))
        baseId = e.profile.agent + QLatin1Char('-') + baseId;
    if (!e.profile.effort.isEmpty() && e.profile.effort != QLatin1String("auto"))
        baseId += QLatin1Char('-') + e.profile.effort;
    e.profile.id = slugId(baseId);

    if (!applyAutoLaunch(e, error))
        return false;

    *out = std::move(e);
    return true;
}

std::optional<OrchestratorConfig> loadOrchestratorConfigFromJson(const QJsonObject &o,
                                                                 const QString &configDir,
                                                                 const QString &configPath,
                                                                 QStringList *errors)
{
    QStringList localErrors;
    QStringList *errs = errors ? errors : &localErrors;

    OrchestratorConfig cfg;
    cfg.configPath = configPath;
    cfg.configDir = configDir.isEmpty() ? QDir::currentPath() : configDir;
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

    QSet<QString> seenIds;
    const QJsonObject agents = o.value("agents").toObject();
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
        if (e.profile.agent.isEmpty()) {
            errs->append(QStringLiteral("agents.%1 exige \"agent\".").arg(it.key()));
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
        for (const QJsonValue &rv : ao.value("roles").toArray()) {
            const QString rs = rv.toString().trimmed();
            if (!rs.isEmpty())
                e.roles << rs;
        }
        e.maxConcurrent = qMax(0, ao.value("max_concurrent").toInt(2));
        e.enabled = ao.value("enabled").toBool(true);
        if (e.profile.command.isEmpty()) {
            QString lerr;
            if (!applyAutoLaunch(e, &lerr)) {
                errs->append(QStringLiteral("agents.%1: %2").arg(it.key(), lerr));
                continue;
            }
        }
        if (ao.value("billing").isObject())
            cfg.billingOverrides.insert(it.key(), router::BillingInfo::fromJson(ao.value("billing").toObject()));
        seenIds.insert(e.profile.id);
        cfg.profiles.append(e);
    }

    // Declarative multi-provider pool (ADR-0027): auto-resolves CLI launches and restricts Auto allowlist strictly.
    QStringList poolAllowedIds;
    const QJsonArray poolArr = o.value("pool").toArray();
    if (!poolArr.isEmpty()) {
        cfg.fromPool = true;
        for (int idx = 0; idx < poolArr.size(); ++idx) {
            const QJsonValue pv = poolArr.at(idx);
            router::ProfileEntry e;
            QString perr;
            if (pv.isString()) {
                if (!OrchestratorConfig::parsePoolSpec(pv.toString(), &e, &perr)) {
                    errs->append(QStringLiteral("pool[%1]: %2").arg(idx).arg(perr));
                    continue;
                }
                e.profile.id = uniqueProfileId(e.profile.id, seenIds);
            } else if (pv.isObject()) {
                const QJsonObject po = pv.toObject();
                e.profile.agent = po.value("provider").toString(po.value("agent").toString()).trimmed().toLower();
                e.profile.model = po.value("model").toString().trimmed();
                if (e.profile.agent.isEmpty()) {
                    if (e.profile.model.startsWith(QLatin1String("opencode-go/"), Qt::CaseInsensitive))
                        e.profile.agent = QStringLiteral("opencode-go");
                    else if (e.profile.model.startsWith(QLatin1String("opencode/"), Qt::CaseInsensitive))
                        e.profile.agent = QStringLiteral("opencode");
                }
                if (e.profile.agent == QLatin1String("claude"))
                    e.profile.agent = QStringLiteral("claude-code");
                if (e.profile.agent.isEmpty() || e.profile.model.isEmpty()) {
                    errs->append(QStringLiteral("pool[%1] exige \"provider\" (ou \"agent\") e \"model\".").arg(idx));
                    continue;
                }
                e.profile.effort = po.value("effort").toString(QStringLiteral("auto")).trimmed().toLower();
                e.profile.mode = po.value("mode").toString().trimmed();
                e.profile.command = po.value("command").toString().trimmed();
                for (const QJsonValue &av : po.value("args").toArray())
                    e.profile.args << av.toString();
                const QJsonObject envObj = po.value("env").toObject();
                for (auto eit = envObj.begin(); eit != envObj.end(); ++eit)
                    e.profile.env.insert(eit.key(), eit.value().toString());
                const QString acc = po.value("account_dir").toString(po.value("account").toString()).trimmed();
                if (!acc.isEmpty())
                    e.profile.accountDir = goals::sandbox::expandHome(acc);
                for (const QJsonValue &w : po.value("sandbox_writable").toArray())
                    e.profile.sandboxWritable << goals::sandbox::expandHome(w.toString());
                for (const QJsonValue &r : po.value("sandbox_readable").toArray())
                    e.profile.sandboxReadable << goals::sandbox::expandHome(r.toString());
                for (const QJsonValue &rv : po.value("roles").toArray()) {
                    const QString rs = rv.toString().trimmed();
                    if (!rs.isEmpty())
                        e.roles << rs;
                }
                e.maxConcurrent = qMax(0, po.value("max_concurrent").toInt(0));
                e.enabled = po.value("enabled").toBool(true);
                const QString reqId = po.value("id").toString().trimmed();
                QString baseId = !reqId.isEmpty() ? reqId : e.profile.model;
                if (reqId.isEmpty() && !baseId.startsWith(e.profile.agent, Qt::CaseInsensitive))
                    baseId = e.profile.agent + QLatin1Char('-') + baseId;
                e.profile.id = uniqueProfileId(baseId, seenIds);
                if (!applyAutoLaunch(e, &perr)) {
                    errs->append(QStringLiteral("pool[%1]: %2").arg(idx).arg(perr));
                    continue;
                }
                if (po.value("billing").isObject())
                    cfg.billingOverrides.insert(e.profile.id, router::BillingInfo::fromJson(po.value("billing").toObject()));
            } else {
                errs->append(QStringLiteral("pool[%1] deve ser string ou objeto.").arg(idx));
                continue;
            }
            seenIds.insert(e.profile.id);
            poolAllowedIds << e.profile.id;
            if (!e.profile.model.isEmpty() && !poolAllowedIds.contains(e.profile.model))
                poolAllowedIds << e.profile.model;
            cfg.profiles.append(e);
        }
    }

    if (cfg.profiles.isEmpty())
        errs->append(QStringLiteral("\"agents\" ou \"pool\" deve declarar ao menos um perfil de agente nativo."));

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

    if (cfg.fromPool) {
        // Wire standard roles to all eligible pool profiles under Strategy::Auto unless overridden in "roles".
        for (const QString &role : standardPoolRoles()) {
            if (cfg.roleOrder.contains(role))
                continue;
            QStringList eligible;
            for (const router::ProfileEntry &e : std::as_const(cfg.profiles)) {
                if (e.enabled && (e.roles.isEmpty() || e.roles.contains(role)))
                    eligible << e.profile.id;
            }
            if (!eligible.isEmpty()) {
                cfg.roleOrder.insert(role, eligible);
                cfg.roleStrategy.insert(role, router::Strategy::Auto);
            }
        }
    }
    if (!cfg.roleOrder.contains(cfg.orchestratorRole) && !cfg.profiles.isEmpty()) {
        cfg.roleOrder.insert(cfg.orchestratorRole, { cfg.profiles.first().profile.id });
        cfg.roleStrategy.insert(cfg.orchestratorRole, cfg.fromPool ? router::Strategy::Auto : router::Strategy::Failover);
    }

    // Parse RSI configuration (ADR-0027) before limits so RSI defaults can apply cleanly.
    const QJsonObject rsiObj = o.value("rsi").toObject();
    if (!rsiObj.isEmpty()) {
        cfg.rsi.enabled = rsiObj.value("enabled").toBool(true);
        cfg.rsi.minDelta = qMax(0.0, rsiObj.value("min_delta").toDouble(0.0));
        cfg.rsi.samples = qBound(1, rsiObj.value("samples").toInt(1), 15);
        cfg.rsi.aggregate = parseAggregate(rsiObj.value("aggregate").toString(QStringLiteral("median")));
        cfg.rsi.confirmSamples = qBound(0, rsiObj.value("confirm_samples").toInt(0), 15);
        cfg.rsi.baselineRequired = rsiObj.value("baseline_required").toBool(true);
        cfg.rsi.stopOnGoal = rsiObj.value("stop_on_goal").toBool(true);
        cfg.rsi.maxWaves = qMax(0, rsiObj.value("max_waves").toInt(0));
        cfg.rsi.sessionMaxTurns = qMax(0, rsiObj.value("session_max_turns").toInt(8));
        cfg.rsi.stallThreshold = qMax(1, rsiObj.value("stall_threshold").toInt(3));
        cfg.rsi.rejectBinaryFiles = rsiObj.value("reject_binary_files").toBool(true);
        cfg.rsi.serializeMetrics = rsiObj.value("serialize_metrics").toBool(true);
        cfg.rsi.warmSlots = rsiObj.value("warm_slots").toBool(true);
        cfg.rsi.pauseS = qMax(0, rsiObj.value("pause_s").toInt(0));
        cfg.rsi.workerMaxToolCalls = qBound(0, rsiObj.value("worker_max_tool_calls").toInt(20), 1000);
        cfg.rsi.softTimeoutS = qBound(0, rsiObj.value("soft_timeout_s").toInt(120), 3600);
        const QString sel = rsiObj.value("selection_mode").toString(QStringLiteral("best_candidate")).trimmed().toLower();
        if (sel == QLatin1String("best_candidate") || sel == QLatin1String("wave_integrate"))
            cfg.rsi.selectionMode = sel;
        else
            errs->append(QStringLiteral("rsi.selection_mode inválido: %1 (use best_candidate ou wave_integrate).").arg(sel));
        const QJsonArray prot = rsiObj.contains("protected_paths")
                ? rsiObj.value("protected_paths").toArray()
                : rsiObj.value("protected").toArray();
        for (const QJsonValue &pv : prot) {
            const QString s = pv.toString().trimmed();
            if (s.isEmpty() || s.startsWith('/') || s.startsWith(':') || s.contains("..")
                || QDir::cleanPath(s) == "." || s.contains(QChar::Null)) {
                errs->append(QStringLiteral("Caminho protegido inválido no RSI."));
                continue;
            }
            if (!cfg.rsi.protectedPaths.contains(s))
                cfg.rsi.protectedPaths << s;
        }
    }

    const QJsonObject lim = o.value("limits").toObject();
    cfg.maxConcurrent = qBound(1, lim.value("max_concurrent").toInt(3), 16);
    if (cfg.rsi.enabled) {
        const int rawTasks = lim.contains("max_tasks") ? lim.value("max_tasks").toInt(0) : 0;
        cfg.maxTasks = rawTasks <= 0 ? 0 : qBound(1, rawTasks, 10000);
        const int rawTurns = lim.contains("max_orchestrator_turns") ? lim.value("max_orchestrator_turns").toInt(0) : 0;
        cfg.maxOrchestratorTurns = rawTurns <= 0 ? 0 : qBound(1, rawTurns, 10000);
    } else {
        cfg.maxTasks = qBound(1, lim.value("max_tasks").toInt(32), 256);
        cfg.maxOrchestratorTurns = qBound(1, lim.value("max_orchestrator_turns").toInt(24), 200);
    }
    cfg.maxDepth = qBound(0, lim.value("max_depth").toInt(3), 3);
    cfg.maxHours = qMax(0.0, lim.value("max_hours").toDouble(0.0));
    cfg.waveTimeoutS = qBound(0, lim.value("wave_timeout_s").toInt(), 604800);
    cfg.turnTimeoutS = qBound(10, lim.value("turn_timeout_s").toInt(900), 86400);
    cfg.maxToolCalls = qBound(0, lim.value("max_tool_calls").toInt(0), 1000);
    cfg.maxWarmSessions = qBound(1, lim.value("max_warm_sessions").toInt(6), 32);
    cfg.idleTtlS = qMax(0, lim.value("idle_ttl_s").toInt(600));
    cfg.autoIntegrate = o.value("auto_integrate").toBool(true);
    cfg.diversityForReview = o.value("diversity_for_review").toBool(true);
    cfg.allowPermissions = o.value("permissions").toString(QStringLiteral("allow")) != QLatin1String("deny");

    const QJsonObject autoObj = o.value("auto").toObject();
    if (!autoObj.isEmpty() || cfg.fromPool) {
        cfg.autoEnabled = autoObj.isEmpty() ? true : autoObj.value("enabled").toBool(true);
        cfg.autoConfig.profile = router::parseAutoProfile(autoObj.value("profile").toString(QStringLiteral("value")));
        for (const QJsonValue &av : autoObj.value("allow_models").toArray()) {
            const QString s = av.toString().trimmed();
            if (!s.isEmpty())
                cfg.autoConfig.allowedModels << s;
        }
        // Strictly confine routing to user's declared pool unless a stricter allow_models was supplied.
        if (cfg.fromPool && cfg.autoConfig.allowedModels.isEmpty())
            cfg.autoConfig.allowedModels = poolAllowedIds;
        cfg.autoConfig.considerEffort = autoObj.value("consider_effort").toBool(true);
        cfg.autoConfig.harmonizeBenchmarks = autoObj.value("harmonize_benchmarks").toBool(true);
        cfg.autoConfig.spreadBusyLoad = autoObj.contains("spread_busy_load")
                ? autoObj.value("spread_busy_load").toBool()
                : (cfg.fromPool || cfg.rsi.enabled);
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

    if (cfg.rsi.enabled) {
        if (cfg.metricCommand.isEmpty())
            errs->append(QStringLiteral("rsi.enabled exige metric.command configurado."));
        if (cfg.metricPattern.isEmpty())
            errs->append(QStringLiteral("rsi.enabled exige metric.pattern configurado."));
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
    const QFileInfo fi(path);
    return loadOrchestratorConfigFromJson(doc.object(), fi.absolutePath(), fi.absoluteFilePath(), errs);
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
