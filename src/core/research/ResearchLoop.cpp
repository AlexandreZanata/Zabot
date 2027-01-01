#include "../goals/RunSupport.h"
#include "../goals/RunStore.h"
#include "ResearchLoop.h"

#include "../goals/Git.h"
#include "../goals/Sandbox.h"
#include "../orchestrator/OrchestratorStore.h"
#include "../util/Async.h"
#include "../util/Command.h"
#include "../workspace/Slots.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QUuid>

#include <algorithm>
#include <cmath>

namespace zabot::research {

namespace {

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

QString sanitizeId(QString s)
{
    s = s.toLower();
    s.replace(QRegularExpression(QStringLiteral("[^a-z0-9-]+")), QStringLiteral("-"));
    while (s.contains(QLatin1String("--")))
        s.replace(QStringLiteral("--"), QStringLiteral("-"));
    s.remove(QRegularExpression(QStringLiteral("^-+|-+$")));
    return s.isEmpty() ? QStringLiteral("lab") : s.left(24);
}

bool writeTextAtomic(const QString &path, const QString &text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    f.write(text.toUtf8());
    return f.commit();
}

QString tailText(const QByteArray &raw, qsizetype maxChars = 600)
{
    QString t = QString::fromUtf8(raw).trimmed();
    t.replace(QLatin1Char('\r'), QLatin1Char(' '));
    if (t.size() > maxChars)
        t = t.right(maxChars);
    return t;
}

} // namespace

QString researchRunsRoot()
{
    const auto root = goals::dataRoot();
    return root.isEmpty() ? QString() : root + "/research";
}

QJsonObject ResearchConfig::toJson() const
{
    QJsonArray pArr;
    for (const QString &id : paperIds)
        pArr.append(id);
    QJsonObject o{
        { QStringLiteral("domain"), domain },
        { QStringLiteral("paper_ids"), pArr },
        { QStringLiteral("custom_papers_path"), customPapersPath },
        { QStringLiteral("num_islands"), numIslands },
        { QStringLiteral("waves_per_epoch"), wavesPerEpoch },
        { QStringLiteral("max_epochs"), maxEpochs },
        { QStringLiteral("reset_island_every"), resetIslandEvery },
        { QStringLiteral("counterproof_command"), counterproofCommand },
        { QStringLiteral("counterproof_timeout_s"), counterproofTimeoutS },
        { QStringLiteral("smoke_command"), smokeCommand },
        { QStringLiteral("goal"), base.goal },
        { QStringLiteral("project_path"), base.projectPath },
        { QStringLiteral("metric_command"), base.metricCommand },
        { QStringLiteral("metric_pattern"), base.metricPattern },
        { QStringLiteral("direction"), base.metricDirection == goals::Direction::Maximize ? QStringLiteral("maximize") : QStringLiteral("minimize") },
        { QStringLiteral("verify_command"), base.verifyCommand },
        { QStringLiteral("sandbox_enabled"), base.sandboxEnabled() },
    };
    o.insert("orchestrator", snapshot);
    if (base.metricTarget)
        o.insert(QStringLiteral("target"), *base.metricTarget);
    return o;
}

QJsonObject ResearchState::toJson() const
{
    QJsonArray pArr;
    for (const QString &id : activePaperIds)
        pArr.append(id);
    QJsonObject o{
        { QStringLiteral("version"), 1 },
        { QStringLiteral("run_id"), runId },
        { QStringLiteral("domain"), domain },
        { QStringLiteral("repo_root"), repoRoot },
        { QStringLiteral("project_rel"), projectRel },
        { QStringLiteral("base_rev"), baseRev },
        { QStringLiteral("target_ref"), targetRef },
        { QStringLiteral("status"), status },
        { QStringLiteral("stop_reason"), stopReason },
        { QStringLiteral("epoch"), epoch },
        { QStringLiteral("total_waves"), totalWaves },
        { QStringLiteral("counterproof_passed"), counterproofPassedCount },
        { QStringLiteral("counterproof_failed"), counterproofFailedCount },
        { QStringLiteral("island_resets"), islandResets },
        { QStringLiteral("best_proven_rev"), bestProvenRev },
        { QStringLiteral("active_papers"), pArr },
        { QStringLiteral("created_at_ms"), double(createdAtMs) },
        { QStringLiteral("updated_at_ms"), double(updatedAtMs) },
    };
    if (baselineMetric)
        o.insert(QStringLiteral("baseline_metric"), *baselineMetric);
    if (bestProvenMetric)
        o.insert(QStringLiteral("best_proven_metric"), *bestProvenMetric);
    o.insert("deadline_ms", deadlineMs);
    o.insert("usage", usage);
    return o;
}

ResearchState ResearchState::fromJson(const QJsonObject &o)
{
    ResearchState s;
    s.runId = o.value(QStringLiteral("run_id")).toString();
    s.domain = o.value(QStringLiteral("domain")).toString();
    s.repoRoot = o.value(QStringLiteral("repo_root")).toString();
    s.projectRel = o.value(QStringLiteral("project_rel")).toString();
    s.baseRev = o.value(QStringLiteral("base_rev")).toString();
    s.targetRef = o.value(QStringLiteral("target_ref")).toString();
    s.status = o.value(QStringLiteral("status")).toString(QStringLiteral("running"));
    s.stopReason = o.value(QStringLiteral("stop_reason")).toString();
    s.epoch = o.value(QStringLiteral("epoch")).toInt();
    s.totalWaves = o.value(QStringLiteral("total_waves")).toInt();
    s.counterproofPassedCount = o.value(QStringLiteral("counterproof_passed")).toInt();
    s.counterproofFailedCount = o.value(QStringLiteral("counterproof_failed")).toInt();
    s.islandResets = o.value(QStringLiteral("island_resets")).toInt();
    s.bestProvenRev = o.value(QStringLiteral("best_proven_rev")).toString();
    if (o.contains(QStringLiteral("baseline_metric")) && o.value(QStringLiteral("baseline_metric")).isDouble())
        s.baselineMetric = o.value(QStringLiteral("baseline_metric")).toDouble();
    if (o.contains(QStringLiteral("best_proven_metric")) && o.value(QStringLiteral("best_proven_metric")).isDouble())
        s.bestProvenMetric = o.value(QStringLiteral("best_proven_metric")).toDouble();
    for (const QJsonValue &v : o.value(QStringLiteral("active_papers")).toArray())
        s.activePaperIds.append(v.toString());
    s.createdAtMs = qint64(o.value(QStringLiteral("created_at_ms")).toDouble());
    s.updatedAtMs = qint64(o.value(QStringLiteral("updated_at_ms")).toDouble());
    s.deadlineMs = o.value("deadline_ms").toInteger();
    s.usage = o.value("usage").toObject();
    return s;
}

QString ResearchLoop::newRunId(const QString &domain)
{
    return QStringLiteral("research-%1-%2")
        .arg(sanitizeId(domain))
        .arg(QDateTime::currentSecsSinceEpoch());
}

std::optional<ResearchState> ResearchLoop::loadState(const QString &runDir)
{
    const auto state = runs::readJson(runDir + "/checkpoint.json").value("state").toObject();
    if (!state.isEmpty())
        return ResearchState::fromJson(state);
    QFile f(runDir + QStringLiteral("/research-state.json"));
    if (!f.open(QIODevice::ReadOnly))
        return std::nullopt;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject())
        return std::nullopt;
    return ResearchState::fromJson(doc.object());
}

ResearchLoop::ResearchLoop(ResearchConfig cfg, Options opts, QObject *parent)
    : QObject(parent)
    , m_cfg(std::move(cfg))
    , m_opts(std::move(opts))
    , m_archive(std::max(1, m_cfg.numIslands), m_cfg.base.metricDirection)
{
    m_cfg.domain = PaperCatalog::normalizeDomain(m_cfg.domain);
    m_cfg.numIslands = std::max(1, m_cfg.numIslands);
    m_cfg.wavesPerEpoch = std::max(1, m_cfg.wavesPerEpoch);
    m_state.runId = m_opts.runId.isEmpty() ? newRunId(m_cfg.domain) : m_opts.runId;
    m_state.domain = m_cfg.domain;
    const QString root = m_opts.runsFolder.isEmpty() ? researchRunsRoot() : m_opts.runsFolder;
    m_runDir = root + QLatin1Char('/') + m_state.runId;
    m_state.targetRef = QStringLiteral("refs/zabot/research/%1/head").arg(m_state.runId);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &) {
        checkControlFiles();
    });
}

ResearchLoop::~ResearchLoop()
{
    if (m_activeCounterproof)
        m_activeCounterproof->cancel();
    if (m_activeEngine) {
        m_activeEngine->disconnect(this);
        delete m_activeEngine.data();
        m_activeEngine = nullptr;
    }
    m_sharedPool.shutdownAll();
    for (auto it = m_sharedIdleSlots.cbegin(); it != m_sharedIdleSlots.cend(); ++it)
        workspace::releaseSlot(it.value(), QString());
    m_sharedIdleSlots.clear();
    if (m_lock)
        m_lock->unlock();
}

void ResearchLoop::say(const QString &line)
{
    emit log(runs::redact(line));
}

void ResearchLoop::appendEvent(const QString &type, const QJsonObject &payload)
{
    QDir().mkpath(m_runDir);
    const QJsonObject ev{
        { QStringLiteral("seq"), double(m_nextSeq++) },
        { QStringLiteral("event_id"), QUuid::createUuid().toString(QUuid::WithoutBraces) },
        { QStringLiteral("type"), type },
        { QStringLiteral("stream_id"), QStringLiteral("research:%1").arg(m_state.runId) },
        { QStringLiteral("recorded_at_ms"), double(nowMs()) },
        { QStringLiteral("payload"), runs::redactFields(payload) },
    };
    m_storageFailed = m_storageFailed || !runs::append(m_runDir + "/research-journal.jsonl",
        QJsonDocument(ev).toJson(QJsonDocument::Compact) + '\n');
}

bool ResearchLoop::publishHead(const QString &expected)
{
    const auto current = util::git(m_state.repoRoot, {"rev-parse", "--verify", m_state.targetRef});
    if (!current.ok() || current.text() != m_state.bestProvenRev) {
        const auto actual = current.ok() ? current.text() : QString();
        if (actual != expected || !util::git(m_state.repoRoot, {"update-ref", m_state.targetRef,
                                                               m_state.bestProvenRev, expected}).ok())
            return false;
    }
    m_publishedRev = m_state.bestProvenRev;
    return true;
}

bool ResearchLoop::saveAll()
{
    m_state.updatedAtMs = nowMs();
    QJsonObject cooldown;
    for (auto it = m_profileCooldownUntilMs.cbegin(); it != m_profileCooldownUntilMs.cend(); ++it)
        cooldown.insert(it.key(), it.value());
    const auto state = m_state.toJson();
    const auto archive = m_archive.toJson();
    const QJsonObject cp{{"state", state}, {"archive", archive}, {"previous_rev", m_publishedRev},
                         {"epoch_active", m_epochInFlight || m_resumeEpoch}, {"epoch_started_ms", m_epochStartedMs},
                         {"cooldown", cooldown}, {"config", m_cfg.toJson()},
                         {"offsets", runs::offsets(m_runDir, "/research-journal.jsonl", m_nextSeq)}};
    // The bundle is authoritative. The two legacy views and the Git ref can be rebuilt from it.
    if (m_storageFailed || !runs::writeJson(m_runDir + "/checkpoint.json", cp)
        || (m_publishedRev != m_state.bestProvenRev && !publishHead(m_publishedRev))
        || !runs::writeJson(m_runDir + "/research-state.json", state)
        || !runs::writeJson(m_runDir + "/archive.json", archive)
        || (m_finished && !runs::writeJson(m_runDir + "/report.json", runs::report(state, m_state.epoch)))) {
        m_storageFailed = true;
        say(QStringLiteral("Falha no checkpoint ou conflito na referência da pesquisa."));
        if (!m_finished)
            finish("failed", QStringLiteral("Falha de persistência."), ExitFailed);
        return false;
    }
    return true;
}

bool ResearchLoop::restore(QString *error)
{
    const auto cp = runs::readJson(m_runDir + "/checkpoint.json");
    const auto state = ResearchState::fromJson(cp.value("state").toObject());
    const auto archive = cp.value("archive").toObject();
    if (state.runId != m_state.runId || state.targetRef != m_state.targetRef || state.repoRoot != m_state.repoRoot
        || state.status == "goal_met" || state.baseRev.isEmpty() || state.bestProvenRev.isEmpty()
        || cp.value("config").toObject() != m_cfg.toJson() || !cp.value("offsets").isObject()
        || archive.value("islands").toArray().size() != m_cfg.numIslands) {
        if (error) *error = QStringLiteral("Checkpoint inválido, incompatível ou já concluído.");
        return false;
    }
    m_state = state;
    if (!runs::recover(m_runDir, "/research-journal.jsonl", cp.value("offsets").toObject(), &m_nextSeq)
        || !runs::writeJson(m_runDir + "/archive.json", archive)
        || !publishHead(cp.value("previous_rev").toString())) {
        if (error) *error = QStringLiteral("Diário incompleto ou referência divergente.");
        return false;
    }
    const auto loaded = ProgramArchive::load(m_runDir + "/archive.json", error);
    if (!loaded)
        return false;
    m_archive = *loaded;
    m_resumeEpoch = cp.value("epoch_active").toBool();
    m_epochStartedMs = cp.value("epoch_started_ms").toInteger();
    const auto cooldown = cp.value("cooldown").toObject();
    for (auto it = cooldown.begin(); it != cooldown.end(); ++it)
        m_profileCooldownUntilMs.insert(it.key(), it.value().toInteger());
    m_state.status = "running";
    m_state.stopReason.clear();
    return true;
}

void ResearchLoop::checkControlFiles()
{
    if (m_finished || m_stopRequested)
        return;
    const QString stopPath = m_runDir + QStringLiteral("/control/stop");
    if (!QFileInfo::exists(stopPath))
        return;
    QString reason = QStringLiteral("pedido do responsavel (zabotctl research stop)");
    QFile f(stopPath);
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        const QString r = o.value(QStringLiteral("reason")).toString().trimmed();
        if (!r.isEmpty())
            reason = r;
    }
    requestStop(reason, QStringLiteral("stopped"));
}

bool ResearchLoop::targetMet(double value) const
{
    if (!m_cfg.base.metricTarget)
        return false;
    const double t = *m_cfg.base.metricTarget;
    return m_cfg.base.metricDirection == goals::Direction::Minimize
               ? (value <= t + 1e-12)
               : (value >= t - 1e-12);
}

bool ResearchLoop::start(QString *error)
{
    if (!runs::validId(m_state.runId) || QFileInfo(m_runDir).isSymLink() || researchRunsRoot().isEmpty()) {
        if (error) *error = QStringLiteral("Identificador ou diretório de pesquisa inválido.");
        return false;
    }
    if (m_cfg.base.projectPath.isEmpty() || !QFileInfo(m_cfg.base.projectPath).isDir()) {
        if (error)
            *error = QStringLiteral("Diretorio do projeto invalido: %1").arg(m_cfg.base.projectPath);
        return false;
    }
    if (m_cfg.base.metricCommand.trimmed().isEmpty()) {
        if (error)
            *error = QStringLiteral("O comando de metrica (--metric-cmd) e obrigatorio no modo research.");
        return false;
    }

    QList<ResearchPaper> catalog = PaperCatalog::builtinPapers();
    if (!m_cfg.customPapersPath.trimmed().isEmpty()) {
        QString loadErr;
        const QList<ResearchPaper> extra = PaperCatalog::loadCustomPapers(m_cfg.customPapersPath, &loadErr);
        if (!loadErr.isEmpty()) {
            if (error)
                *error = loadErr;
            return false;
        }
        catalog.append(extra);
    }
    const QStringList unknownPapers = PaperCatalog::unknownPaperIds(catalog, m_cfg.paperIds);
    if (!unknownPapers.isEmpty()) {
        if (error)
            *error = QStringLiteral("Papers desconhecidos: %1").arg(unknownPapers.join(QStringLiteral(", ")));
        return false;
    }
    m_papers = PaperCatalog::selectPapers(catalog, m_cfg.paperIds, m_cfg.domain);
    if (m_papers.isEmpty()) {
        if (error)
            *error = QStringLiteral("Nenhum paper cientifico encontrado para o filtro informado.");
        return false;
    }
    m_state.activePaperIds.clear();
    for (const ResearchPaper &p : std::as_const(m_papers))
        m_state.activePaperIds.append(p.id);

    QDir().mkpath(m_runDir + QStringLiteral("/control"));
    QDir().mkpath(m_runDir + QStringLiteral("/epochs"));
    QDir().mkpath(m_runDir + QStringLiteral("/logs"));

    m_lock = std::make_unique<QLockFile>(m_runDir + QStringLiteral("/research.lock"));
    m_lock->setStaleLockTime(0);
    if (!m_lock->tryLock(0)) {
        if (error)
            *error = QStringLiteral("O run de pesquisa %1 ja esta em execucao.").arg(m_state.runId);
        return false;
    }

    if (runs::redactFields(m_cfg.toJson()) != m_cfg.toJson()) {
        if (error) *error = QStringLiteral("Remova as credenciais da configuração. Use o ambiente do processo.");
        return false;
    }

    // Resolve repository root and HEAD commit without blocking UI (CLI worker startup).
    const util::CommandResult top = util::git(m_cfg.base.projectPath, { QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel") });
    if (!top.ok()) {
        if (error)
            *error = QStringLiteral("O diretorio nao e um repositorio git: %1").arg(m_cfg.base.projectPath);
        return false;
    }
    const util::CommandResult head = util::git(top.text(), { QStringLiteral("rev-parse"), QStringLiteral("HEAD") });
    if (!head.ok()) {
        if (error)
            *error = QStringLiteral("Nao foi possivel ler HEAD do repositorio: %1").arg(head.failure());
        return false;
    }
    m_state.repoRoot = top.text();
    m_state.baseRev = head.text();
    m_state.projectRel = QDir(m_state.repoRoot).relativeFilePath(QFileInfo(m_cfg.base.projectPath).canonicalFilePath());
    if (m_state.projectRel == QLatin1String("."))
        m_state.projectRel.clear();
    m_state.bestProvenRev = m_state.baseRev;
    m_state.createdAtMs = nowMs();

    if (m_opts.resume) {
        if (!restore(error))
            return false;
        appendEvent("research.run_resumed", {{"epoch", m_state.epoch}, {"epoch_active", m_resumeEpoch}});
    } else {
        if (QFileInfo::exists(m_runDir + "/checkpoint.json") || QFileInfo::exists(m_runDir + "/research-state.json")
            || util::git(m_state.repoRoot, {"rev-parse", "--verify", m_state.targetRef}).ok()
            || !runs::writeJson(m_runDir + "/config.json", m_cfg.toJson())) {
            if (error) *error = QStringLiteral("Não foi possível criar o run. Confira o ID ou use resume.");
            return false;
        }
        appendEvent(QStringLiteral("research.run_started"), QJsonObject{
            { QStringLiteral("run_id"), m_state.runId },
            { QStringLiteral("domain"), m_state.domain },
            { QStringLiteral("num_islands"), m_cfg.numIslands },
            { QStringLiteral("waves_per_epoch"), m_cfg.wavesPerEpoch },
            { QStringLiteral("max_epochs"), m_cfg.maxEpochs },
            { QStringLiteral("papers"), QJsonArray::fromStringList(m_state.activePaperIds) },
            { QStringLiteral("base_rev"), m_state.baseRev },
            { QStringLiteral("counterproof_enabled"), !m_cfg.counterproofCommand.trimmed().isEmpty() },
        });
    }
    m_state.deadlineMs = runs::deadline(m_state.createdAtMs, m_cfg.base.maxHours);
    if (!saveAll()) {
        if (error) *error = QStringLiteral("Não foi possível salvar o checkpoint.");
        return false;
    }
    QFile::remove(m_runDir + "/control/stop");
    m_watcher.addPath(m_runDir + "/control");
    runs::heartbeat(m_heartbeat, m_runDir);
    runs::armDeadline(m_deadlineTimer, m_state.deadlineMs, [this]() {
        requestStop(QStringLiteral("Tempo limite total atingido."), "limit_reached");
    });
    if (m_finished)
        return true;

    say(QStringLiteral("Pesquisa RSI %1 iniciada (dominio=%2, ilhas=%3, papers=%4, contraprova=%5).")
            .arg(m_state.runId, m_state.domain)
            .arg(m_cfg.numIslands)
            .arg(m_state.activePaperIds.join(QLatin1Char(',')))
            .arg(m_cfg.counterproofCommand.trimmed().isEmpty() ? QStringLiteral("desligada") : QStringLiteral("ligada")));

    QTimer::singleShot(0, this, &ResearchLoop::startNextEpoch);
    return true;
}

void ResearchLoop::requestStop(const QString &reason, const QString &status)
{
    if (m_finished || m_stopRequested)
        return;
    m_stopRequested = true;
    m_stopStatus = status;
    m_stopReason = reason;
    say(QStringLiteral("Parando pesquisa %1: %2").arg(m_state.runId, reason));
    if (m_activeCounterproof) {
        m_activeCounterproof->cancel();
        finish(status, reason, status == QLatin1String("limit_reached") ? ExitLimit : ExitStopped);
        return;
    }
    if (m_activeEngine) {
        m_activeEngine->requestStop(reason, status);
        return;
    }
    finish(status, reason, status == QLatin1String("limit_reached") ? ExitLimit : ExitStopped);
}

QString ResearchLoop::writeEpochInstructions(int epoch, int island, const QString &tacticLabel)
{
    const ResearchPaper &primary = m_papers.at((epoch - 1) % m_papers.size());
    const InspirationPack pack = m_archive.sampleInspirations(
        island, 3, 4, quint64(epoch) * 1315423911ULL + quint64(island));

    // Keep epoch instructions compact to avoid token/latency bloat (ADR-0028 v3).
    QString md = QStringLiteral("## Pesquisa RSI — epoca %1 · ilha %2/%3 · `%4` (`%5`)\n")
                     .arg(epoch)
                     .arg(island + 1)
                     .arg(m_cfg.numIslands)
                     .arg(primary.id, tacticLabel);
    for (int i = 0; i < primary.promptTactics.size() && i < 2; ++i)
        md += QStringLiteral("- %1\n").arg(primary.promptTactics.at(i));
    if (m_state.baselineMetric || m_state.bestProvenMetric || m_cfg.base.metricTarget) {
        md += QStringLiteral("- Metrica:");
        if (m_state.baselineMetric)
            md += QStringLiteral(" baseline `%1`").arg(*m_state.baselineMetric, 0, 'g', 10);
        if (m_state.bestProvenMetric)
            md += QStringLiteral(" · melhor comprovada `%1` (`%2`)")
                      .arg(*m_state.bestProvenMetric, 0, 'g', 10)
                      .arg(m_state.bestProvenRev.left(12));
        if (m_cfg.base.metricTarget) {
            md += QStringLiteral(" · alvo `%1` (%2)")
                      .arg(*m_cfg.base.metricTarget, 0, 'g', 10)
                      .arg(m_cfg.base.metricDirection == goals::Direction::Maximize ? QStringLiteral("maximize") : QStringLiteral("minimize"));
        }
        md += QLatin1Char('\n');
    }
    md += QStringLiteral("- Eficiencia: instrua cada worker a implementar uma solucao algoritmica direta (sem tabelas hardcoded nem loops lentos), "
                         "rodar no maximo 2 medicoes e encerrar assim que passar nos testes locais.\n");

    if (!pack.elites.isEmpty()) {
        md += QStringLiteral("\n### Elites desta ilha (FunSearch best-shot)\n");
        for (const CandidateEntry &e : pack.elites) {
            md += QStringLiteral("- `%1` · metrica `%2` · tatica `%3` · perfil `%4` · %5\n")
                      .arg(e.candidateId)
                      .arg(e.metric ? QString::number(*e.metric, 'g', 10) : QStringLiteral("—"))
                      .arg(e.paperTactic, e.profile, e.summary.left(120));
        }
    }
    if (!pack.skestShared.isEmpty()) {
        md += QStringLiteral("\n### Lemas compartilhados de outras ilhas (AlphaGeometry 2 SKEST)\n");
        for (const CandidateEntry &e : pack.skestShared) {
            md += QStringLiteral("- [ilha %1] `%2` · metrica `%3` · tatica `%4` · %5\n")
                      .arg(e.island + 1)
                      .arg(e.candidateId)
                      .arg(e.metric ? QString::number(*e.metric, 'g', 10) : QStringLiteral("—"))
                      .arg(e.paperTactic, e.summary.left(120));
        }
    }
    if (!pack.failures.isEmpty()) {
        md += QStringLiteral("\n### Falhas e contraexemplos recentes — NAO REPITA (AlphaEvolve / SCoRe)\n");
        for (const FailureLesson &f : pack.failures) {
            md += QStringLiteral("- [epoca %1, estagio `%2`, tatica `%3`] %4\n")
                      .arg(f.epoch)
                      .arg(f.stage, f.paperTactic, f.reason.left(160));
        }
    }
    if (!m_cfg.counterproofCommand.trimmed().isEmpty()) {
        md += QStringLiteral("\n### Estagio 3 — Contraprova automatica (sem rede)\n");
        md += QStringLiteral("NAO peca aos workers para rodar `%1`: o Zabot executa essa contraprova automaticamente em snapshot limpo apos a onda. "
                             "Solucoes com tabelas fixas proibidas, overfitting ou hardcoding serao rejeitadas.\n")
                  .arg(m_cfg.counterproofCommand);
    }
    if (!m_cfg.smokeCommand.trimmed().isEmpty())
        md += QStringLiteral("\n### Smoke rapido (Estagio 1)\n- `%1`\n").arg(m_cfg.smokeCommand);

    const QString path = m_runDir + QStringLiteral("/instructions-epoch-%1.md").arg(epoch);
    writeTextAtomic(path, md);
    return path;
}

void ResearchLoop::startNextEpoch()
{
    if (m_finished || m_epochInFlight)
        return;
    checkControlFiles();
    if (m_stopRequested || m_finished)
        return;
    if (m_cfg.base.rsi.stopOnGoal && m_state.bestProvenMetric && targetMet(*m_state.bestProvenMetric)) {
        finish("goal_met", QStringLiteral("Meta já comprovada."), ExitGoalMet);
        return;
    }
    if (!m_resumeEpoch && m_cfg.maxEpochs > 0 && m_state.epoch >= m_cfg.maxEpochs) {
        finish(QStringLiteral("limit_reached"),
               QStringLiteral("Limite de %1 epocas de pesquisa atingido.").arg(m_cfg.maxEpochs),
               ExitLimit);
        return;
    }

    qint64 earliest = std::numeric_limits<qint64>::max();
    for (const auto &profile : std::as_const(m_cfg.base.profiles))
        earliest = qMin(earliest, m_profileCooldownUntilMs.value(profile.profile.id));
    if (!m_resumeEpoch && earliest != std::numeric_limits<qint64>::max() && earliest > nowMs()) {
        QTimer::singleShot(int(qBound<qint64>(1LL, earliest - nowMs(), 600000LL)), this, &ResearchLoop::startNextEpoch);
        return;
    }
    const bool recovering = std::exchange(m_resumeEpoch, false);
    const int epoch = m_state.epoch + (recovering ? 0 : 1);
    const int island = (epoch - 1) % m_cfg.numIslands;
    const ResearchPaper &paper = m_papers.at((epoch - 1) % m_papers.size());
    const QString tacticLabel = paper.mechanisms.isEmpty() ? paper.id : paper.id + QLatin1Char(':') + paper.mechanisms.first();
    const QString baseRev = m_archive.baseRevForIsland(island).isEmpty() ? m_state.baseRev : m_archive.baseRevForIsland(island);
    const QString instrPath = writeEpochInstructions(epoch, island, tacticLabel);

    orchestrator::OrchestratorConfig eCfg = m_cfg.base;
    eCfg.baseRef = baseRev;
    eCfg.instructionsPath = instrPath;
    eCfg.rsi.enabled = true;
    eCfg.rsi.maxWaves = m_cfg.wavesPerEpoch;
    // Hand off to Stage-3 counterproof as soon as a wave reaches the target metric.
    eCfg.rsi.stopOnGoal = m_cfg.base.rsi.stopOnGoal;
    // Adaptive soft-timeout backoff: if prior epochs recorded worker timeouts, grant extra headroom up to turnTimeoutS.
    bool sawWorkerTimeout = false;
    for (const FailureLesson &fl : m_archive.failures()) {
        if (fl.stage == QLatin1String("worker_timeout")) {
            sawWorkerTimeout = true;
            break;
        }
    }
    if (sawWorkerTimeout && eCfg.rsi.softTimeoutS > 0)
        eCfg.rsi.softTimeoutS = qMin(eCfg.turnTimeoutS, qMax(eCfg.rsi.softTimeoutS, 180));
    applyCooldownFilter(eCfg);

    // Diversify evolutionary islands across verified models/providers when multiple profiles are configured.
    if (m_cfg.numIslands > 1 && eCfg.profiles.size() > 1) {
        const int shift = island % int(eCfg.profiles.size());
        if (shift > 0)
            std::rotate(eCfg.profiles.begin(), eCfg.profiles.begin() + shift, eCfg.profiles.end());
        QStringList primaryOrder;
        for (const router::ProfileEntry &pe : std::as_const(eCfg.profiles))
            primaryOrder.append(pe.profile.id);
        for (auto it = eCfg.roleOrder.begin(); it != eCfg.roleOrder.end(); ++it) {
            if (it.value().size() > 1) {
                const int rShift = island % int(it.value().size());
                if (rShift > 0)
                    std::rotate(it.value().begin(), it.value().begin() + rShift, it.value().end());
            }
        }
        static const QStringList kWorkerRoles{
            QStringLiteral("implement"), QStringLiteral("algorithm"), QStringLiteral("heavy"),
            QStringLiteral("research"), QStringLiteral("repair"),
        };
        for (const QString &role : kWorkerRoles) {
            if (!eCfg.roleOrder.contains(role))
                eCfg.roleOrder.insert(role, primaryOrder);
            eCfg.roleStrategy.insert(role, router::Strategy::Rotate);
        }
    }
    const QString islandPrimaryProfile = eCfg.profiles.isEmpty() ? QString() : eCfg.profiles.first().profile.id;

    const QString epochId = QStringLiteral("epoch-%1").arg(epoch);
    orchestrator::OrchestratorEngine::Options eOpts;
    eOpts.runId = epochId;
    eOpts.zabotctlPath = m_opts.zabotctlPath;
    eOpts.runsFolder = m_runDir + QStringLiteral("/epochs");
    eOpts.slotsFolder = m_runDir + QStringLiteral("/workspaces");
    eOpts.refPrefix = QStringLiteral("refs/zabot/research/%1/e%2").arg(m_state.runId).arg(epoch);
    eOpts.goalOverride = m_cfg.base.goal;
    eOpts.sharedPool = &m_sharedPool;
    eOpts.sharedIdleSlots = &m_sharedIdleSlots;
    eOpts.sharedHubSocketPath = m_runDir + QStringLiteral("/hub.sock");
    const IslandStats islStats = m_archive.islandStats(island);
    if (islStats.bestMetric && !islStats.bestRev.isEmpty() && islStats.bestRev == baseRev) {
        eOpts.precomputedBaselineMetric = islStats.bestMetric;
        eOpts.precomputedBaselineRev = baseRev;
    } else if (m_state.baselineMetric && baseRev == m_state.baseRev) {
        eOpts.precomputedBaselineMetric = m_state.baselineMetric;
        eOpts.precomputedBaselineRev = baseRev;
    }

    m_epochInFlight = true;
    if (recovering) {
        const auto epochDir = eOpts.runsFolder + '/' + epochId;
        if (QFileInfo::exists(epochDir + "/run.json")) {
            const auto saved = orchestrator::OrchestratorStore::loadState(epochDir);
            if (!saved) {
                finish("failed", QStringLiteral("Checkpoint da época inválido."), ExitFailed);
                return;
            }
            if (saved->status == "goal_met" || saved->status == "limit_reached" || saved->status == "completed") {
                onEpochFinished(epoch, island, tacticLabel, baseRev, epochDir, saved->status == "limit_reached" ? 4 : 0);
                return;
            }
            eOpts.resume = true;
        }
    } else {
        m_epochStartedMs = nowMs();
        m_state.epoch = epoch;
        appendEvent(QStringLiteral("research.epoch_started"), QJsonObject{
            { QStringLiteral("epoch"), epoch },
            { QStringLiteral("island"), island },
            { QStringLiteral("tactic"), tacticLabel },
            { QStringLiteral("base_rev"), baseRev },
            { QStringLiteral("island_primary_profile"), islandPrimaryProfile },
            { QStringLiteral("shared_warm_count"), m_sharedPool.warmCount() },
        });
        if (!saveAll())
            return;
    }
    say(QStringLiteral("[research] epoca %1 (ilha %2/%3, perfil %4, tatica %5, base %6, warm %7)")
            .arg(epoch)
            .arg(island + 1)
            .arg(m_cfg.numIslands)
            .arg(islandPrimaryProfile, tacticLabel, baseRev.left(12))
            .arg(m_sharedPool.warmCount()));

    auto *engine = new orchestrator::OrchestratorEngine(eCfg, eOpts, this);
    m_activeEngine = engine;
    connect(engine, &orchestrator::OrchestratorEngine::log, this, &ResearchLoop::say);
    connect(engine, &orchestrator::OrchestratorEngine::finished, this,
            [this, engine, epoch, island, tacticLabel, baseRev](int rc) {
        const QString epochDir = engine->runDir();
        m_activeEngine = nullptr;
        engine->deleteLater();
        onEpochFinished(epoch, island, tacticLabel, baseRev, epochDir, rc);
    });
    QString err;
    if (!engine->start(&err)) {
        m_activeEngine = nullptr;
        delete engine;
        finish(QStringLiteral("failed"), QStringLiteral("Falha ao iniciar epoca %1: %2").arg(epoch).arg(err), ExitFailed);
    }
}

void ResearchLoop::recordQuotaCooldownsFromEpoch(const QString &epochDir)
{
    QFile jf(epochDir + QStringLiteral("/journal.jsonl"));
    if (!jf.open(QIODevice::ReadOnly))
        return;
    while (!jf.atEnd()) {
        const QByteArray line = jf.readLine().trimmed();
        if (line.isEmpty() || !line.contains("quota"))
            continue;
        const QJsonObject ev = QJsonDocument::fromJson(line).object();
        const QJsonObject payload = ev.value(QStringLiteral("payload")).toObject();
        if (payload.value(QStringLiteral("reason")).toString() != QLatin1String("quota"))
            continue;
        const QString sid = payload.value(QStringLiteral("session_id")).toString();
        const int bar = sid.indexOf(QLatin1Char('|'));
        const QString profileId = (bar >= 0) ? sid.mid(bar + 1) : QString();
        if (!profileId.isEmpty())
            m_profileCooldownUntilMs.insert(profileId, ev.value("recorded_at_ms").toInteger() + 600000);
    }
}

void ResearchLoop::applyCooldownFilter(orchestrator::OrchestratorConfig &cfg) const
{
    if (m_profileCooldownUntilMs.isEmpty() || cfg.profiles.size() <= 1)
        return;
    const qint64 now = nowMs();
    QList<router::ProfileEntry> healthy;
    QSet<QString> healthyIds;
    for (const router::ProfileEntry &pe : cfg.profiles) {
        if (m_profileCooldownUntilMs.value(pe.profile.id, 0) > now)
            continue;
        healthy.append(pe);
        healthyIds.insert(pe.profile.id);
    }
    if (healthy.isEmpty() || healthy.size() == cfg.profiles.size())
        return;
    cfg.profiles = healthy;
    for (auto it = cfg.roleOrder.begin(); it != cfg.roleOrder.end(); ++it) {
        QStringList filtered;
        for (const QString &id : it.value()) {
            if (healthyIds.contains(id))
                filtered.append(id);
        }
        if (!filtered.isEmpty())
            it.value() = filtered;
    }
}

void ResearchLoop::onEpochFinished(int epoch, int island, const QString &tacticLabel,
                                   const QString &epochBaseRev, const QString &epochDir, int exitCode)
{
    if (m_finished)
        return;
    if (m_stopRequested) {
        finish(m_stopStatus, m_stopReason, m_stopStatus == "limit_reached" ? ExitLimit : ExitStopped);
        return;
    }
    recordQuotaCooldownsFromEpoch(epochDir);

    const auto stOpt = orchestrator::OrchestratorStore::loadState(epochDir);
    if (!stOpt) {
        finish("failed", QStringLiteral("Estado da época indisponível."), ExitFailed);
        return;
    }

    const orchestrator::OrchestratorState &es = *stOpt;
    if (exitCode != 0 && exitCode != 4) {
        finish(es.status == "stopped" ? "stopped" : "failed", es.stopReason, exitCode);
        return;
    }
    m_epochUsage = es.usage;
    runs::accumulate(m_state.usage, es.usage);
    m_state.totalWaves += es.rsiWave;
    if (!m_state.baselineMetric && es.baselineMetric) {
        m_state.baselineMetric = es.baselineMetric;
        m_archive.setBaseline(m_state.baseRev, *es.baselineMetric);
    }

    // Collect tokens, wall duration, and failed/timed-out task lessons from this epoch.
    qint64 epochTokens = 0;
    QHash<QString, qint64> taskTokens;
    for (const QJsonValue &tv : es.graph.value(QStringLiteral("tasks")).toArray()) {
        const QJsonObject to = tv.toObject();
        const QString tid = to.value(QStringLiteral("task_id")).toString();
        const qint64 tok = qint64(to.value(QStringLiteral("usage")).toObject().value(QStringLiteral("total_tokens")).toDouble());
        taskTokens.insert(tid, tok);
        epochTokens += tok;
        const QString status = to.value(QStringLiteral("status")).toString();
        if (status == QLatin1String("failed")) {
            const QString errTxt = to.value(QStringLiteral("error")).toString().trimmed();
            const QString title = to.value(QStringLiteral("title")).toString().trimmed();
            const bool isTimeout = errTxt.contains(QStringLiteral("tempo limite"), Qt::CaseInsensitive)
                                   || errTxt.contains(QStringLiteral("timeout"), Qt::CaseInsensitive);
            FailureLesson fl;
            fl.island = island;
            fl.epoch = epoch;
            fl.candidateId = QStringLiteral("e%1-%2").arg(epoch).arg(tid);
            fl.paperTactic = tacticLabel;
            fl.stage = isTimeout ? QStringLiteral("worker_timeout") : QStringLiteral("worker_failed");
            fl.reason = isTimeout
                            ? QStringLiteral("timeout em \"%1\" — evite busca/forca bruta lenta; use solucao mais direta").arg(title.left(120))
                            : QStringLiteral("%1: %2").arg(title.left(80), errTxt.left(180));
            fl.recordedAtMs = nowMs();
            m_archive.recordFailure(fl);
        }
    }

    const IslandStats beforeIsl = m_archive.islandStats(island);
    CandidateEntry bestCand;
    bool hasBestCand = false;
    const qint64 epochWallMs = nowMs() - m_epochStartedMs;

    for (const orchestrator::RsiRecord &rec : es.rsiHistory) {
        if (rec.outcome == QLatin1String("baseline"))
            continue;
        CandidateEntry c;
        c.candidateId = QStringLiteral("e%1-%2").arg(epoch).arg(rec.taskId.isEmpty() ? QStringLiteral("cand") : rec.taskId);
        c.parentId = beforeIsl.bestCandidateId;
        c.island = island;
        c.epoch = epoch;
        c.wave = rec.wave;
        c.rev = rec.rev;
        c.profile = rec.profile;
        c.effort = rec.effort;
        c.paperTactic = tacticLabel;
        c.metric = rec.metric;
        c.tokens = taskTokens.value(rec.taskId);
        c.wallMs = epochWallMs;
        c.summary = rec.reason;
        const bool isKept = (rec.outcome == QLatin1String("kept"));
        c.verified = isKept;

        if (isKept && rec.metric && rec.rev != epochBaseRev && !rec.rev.isEmpty()) {
            // A candidate that does not beat the island's proven best cannot improve the archive; skip Stage-3 cost.
            const bool improvesIsland = !beforeIsl.bestMetric || m_archive.isBetter(*rec.metric, *beforeIsl.bestMetric);
            if (improvesIsland
                && (!hasBestCand || !bestCand.metric || m_archive.isBetter(*rec.metric, *bestCand.metric))) {
                bestCand = c;
                hasBestCand = true;
            }
            if (!improvesIsland)
                continue;
            if (m_cfg.counterproofCommand.trimmed().isEmpty()) {
                c.counterproofPassed = true;
                c.counterproofReason = QStringLiteral("sem contraprova configurada");
                m_archive.recordCandidate(c);
            }
        } else {
            c.counterproofPassed = false;
            c.counterproofReason = rec.reason.isEmpty() ? rec.outcome : rec.reason;
            m_archive.recordCandidate(c);
        }
    }

    // If the epoch has a promising kept candidate and Stage-3 counterproof is enabled, verify it first.
    if (hasBestCand && !m_cfg.counterproofCommand.trimmed().isEmpty() && !m_stopRequested) {
        runCounterproof(epoch, island, bestCand, epochDir);
        return;
    }

    // Only promote a non-baseline proven candidate into bestProvenMetric (never promote the unimproved baseline).
    if (m_archive.globalBestMetric() && !m_archive.globalBestRev().isEmpty()
        && m_archive.globalBestRev() != m_state.baseRev) {
        if (!m_state.bestProvenMetric || m_archive.isBetter(*m_archive.globalBestMetric(), *m_state.bestProvenMetric)) {
            m_state.bestProvenMetric = m_archive.globalBestMetric();
            m_state.bestProvenRev = m_archive.globalBestRev();
        }
    }
    const IslandStats afterIsl = m_archive.islandStats(island);
    const bool improved = afterIsl.bestMetric && (!beforeIsl.bestMetric || m_archive.isBetter(*afterIsl.bestMetric, *beforeIsl.bestMetric));
    m_archive.markEpochComplete(island, improved);
    const int resetIdx = m_archive.maybeResetWeakestIsland(epoch, m_cfg.resetIslandEvery, tacticLabel);
    if (resetIdx >= 0) {
        ++m_state.islandResets;
        appendEvent(QStringLiteral("research.island_reset"), QJsonObject{
            { QStringLiteral("epoch"), epoch },
            { QStringLiteral("island"), resetIdx },
            { QStringLiteral("seed_rev"), m_archive.globalBestRev() },
        });
    }
    appendEvent(QStringLiteral("research.epoch_finished"), QJsonObject{
        { QStringLiteral("epoch"), epoch },
        { QStringLiteral("island"), island },
        { QStringLiteral("improved"), improved },
        {"usage", m_epochUsage},
        { QStringLiteral("tokens"), m_epochUsage.value("total_tokens").toDouble(epochTokens) },
        { QStringLiteral("wall_ms"), double(epochWallMs) },
        { QStringLiteral("exit_code"), exitCode },
        { QStringLiteral("best_proven_metric"), m_state.bestProvenMetric ? QJsonValue(*m_state.bestProvenMetric) : QJsonValue() },
    });
    m_epochInFlight = false;
    if (!saveAll())
        return;

    if (m_stopRequested) {
        finish(QStringLiteral("stopped"), QStringLiteral("parado pelo usuario"), ExitStopped);
        return;
    }
    if (m_cfg.base.rsi.stopOnGoal && m_state.bestProvenMetric && targetMet(*m_state.bestProvenMetric)) {
        finish(QStringLiteral("goal_met"),
               QStringLiteral("Meta cientifica atingida e comprovada (%1 vs alvo %2).")
                   .arg(*m_state.bestProvenMetric, 0, 'g', 10)
                   .arg(*m_cfg.base.metricTarget, 0, 'g', 10),
               ExitGoalMet);
        return;
    }
    QTimer::singleShot(0, this, &ResearchLoop::startNextEpoch);
}

void ResearchLoop::exportArchiveToDir(const QString &rev, const QString &destDir,
                                      std::function<void(bool ok, const QString &err)> done)
{
    util::runInWorker(this, [repo = m_state.repoRoot, rev, destDir]() -> QString {
        if (QFileInfo(destDir).isSymLink())
            return QStringLiteral("Diretório temporário inválido.");
        QDir(destDir).removeRecursively();
        if (!QDir().mkpath(destDir))
            return QStringLiteral("Falha ao criar diretorio temporario de contraprova.");
        const QString cmd = QStringLiteral("git -C \"$1\" archive \"$2\" | tar -x -C \"$3\"");
        const util::CommandResult r = util::runCommand(
            QStringLiteral("/bin/sh"), { QStringLiteral("-c"), cmd, QStringLiteral("zabot-export"), repo, rev, destDir },
            repo, QProcessEnvironment::systemEnvironment(), 60000);
        if (!r.ok())
            return r.failure();
        return QString();
    }, [done = std::move(done)](const QString &err) {
        done(err.isEmpty(), err);
    });
}

void ResearchLoop::runCounterproof(int epoch, int island, const CandidateEntry &rawCand, const QString &epochDir)
{
    Q_UNUSED(epochDir);
    const QString cpDir = m_runDir + QStringLiteral("/counterproof-e%1").arg(epoch);
    const QString workDir = m_state.projectRel.isEmpty() ? cpDir : (cpDir + QLatin1Char('/') + m_state.projectRel);
    say(QStringLiteral("[research] Estagio 3 contraprova em %1 (candidata %2, metrica %3)...")
            .arg(rawCand.rev.left(12), rawCand.candidateId)
            .arg(rawCand.metric ? *rawCand.metric : 0.0, 0, 'g', 10));

    exportArchiveToDir(rawCand.rev, cpDir, [this, epoch, island, rawCand, cpDir, workDir](bool ok, const QString &err) {
        if (m_finished) {
            QDir(cpDir).removeRecursively();
            return;
        }
        if (!ok) {
            QDir(cpDir).removeRecursively();
            CandidateEntry fail = rawCand;
            fail.counterproofPassed = false;
            fail.counterproofReason = QStringLiteral("falha ao exportar snapshot: %1").arg(err);
            m_archive.recordCandidate(fail);
            m_archive.markEpochComplete(island, false);
            m_epochInFlight = false;
            appendEvent("research.epoch_finished", {{"epoch", epoch}, {"island", island}, {"error", "export_failed"}});
            if (!saveAll())
                return;
            QTimer::singleShot(0, this, &ResearchLoop::startNextEpoch);
            return;
        }

        // Sandbox Stage-3 counterproof with zero network and read-only protected paths (INV-07, INV-08).
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("PYTHONDONTWRITEBYTECODE"), QStringLiteral("1"));
        QString prog = QStringLiteral("/bin/sh");
        QStringList args{ QStringLiteral("-c"), m_cfg.counterproofCommand };
        if (m_cfg.base.sandboxEnabled() && goals::sandbox::available()) {
            goals::SandboxPolicy pol;
            pol.enabled = true;
            pol.hideHome = true;
            pol.network = false;
            pol.failClosedNetwork = true;
            pol.toolchains = true;
            pol.useZabotSandbox = true;
            pol.useSystemdScope = m_cfg.base.sandbox.useSystemdScope;
            pol.memoryMax = m_cfg.base.sandbox.memoryMax.isEmpty() ? "2G" : m_cfg.base.sandbox.memoryMax;
            pol.tasksMax = m_cfg.base.sandbox.tasksMax > 0 ? m_cfg.base.sandbox.tasksMax : 256;
            pol.writable << cpDir;
            pol.cwd = workDir;
            for (const QString &prot : m_cfg.base.rsi.protectedPaths) {
                const QString full = QFileInfo(workDir + '/' + prot).canonicalFilePath();
                if (full.startsWith(workDir + '/'))
                    pol.guarded << full;
            }
            goals::sandbox::wrap(pol, env, &prog, &args);
        }

        goals::ProcessTask::Options po;
        po.program = prog;
        po.args = args;
        po.cwd = workDir;
        po.timeoutMs = std::max(10, m_cfg.counterproofTimeoutS) * 1000;
        po.env = env;
        po.logPath = m_runDir + QStringLiteral("/logs/counterproof-e%1.log").arg(epoch);

        const IslandStats beforeIsl = m_archive.islandStats(island);
        m_activeCounterproof = goals::ProcessTask::start(this, po,
                [this, epoch, island, rawCand, cpDir, beforeIsl](const goals::ProcessResult &pr) {
            m_activeCounterproof = nullptr;
            QDir(cpDir).removeRecursively();
            if (m_finished || m_stopRequested)
                return;

            CandidateEntry finalCand = rawCand;
            finalCand.counterproofPassed = pr.ok();
            finalCand.counterproofReason = pr.ok() ? QStringLiteral("contraprova passou") : tailText(pr.output, 400);
            if (finalCand.counterproofReason.isEmpty() && !pr.ok())
                finalCand.counterproofReason = pr.describe();

            bool globalImproved = false;
            if (pr.ok()) {
                ++m_state.counterproofPassedCount;
                const std::optional<double> prevBest = m_state.bestProvenMetric;
                globalImproved = m_archive.recordCandidate(finalCand);
                if (globalImproved || (!m_state.bestProvenMetric && finalCand.metric)) {
                    m_state.bestProvenMetric = m_archive.globalBestMetric();
                    m_state.bestProvenRev = m_archive.globalBestRev();
                    if (globalImproved && prevBest && m_state.bestProvenMetric) {
                        say(QStringLiteral("  [progresso RSI] melhor comprovada avancou: %1 -> %2")
                                .arg(*prevBest, 0, 'g', 10)
                                .arg(*m_state.bestProvenMetric, 0, 'g', 10));
                    }
                }
                appendEvent(QStringLiteral("research.counterproof_passed"), QJsonObject{
                    { QStringLiteral("epoch"), epoch },
                    { QStringLiteral("island"), island },
                    { QStringLiteral("candidate_id"), finalCand.candidateId },
                    { QStringLiteral("rev"), finalCand.rev },
                    { QStringLiteral("metric"), finalCand.metric ? QJsonValue(*finalCand.metric) : QJsonValue() },
                    { QStringLiteral("duration_ms"), double(pr.durationMs) },
                });
                say(QStringLiteral("  [contraprova OK] %1 metrica=%2 (%3 ms)")
                        .arg(finalCand.candidateId)
                        .arg(finalCand.metric ? *finalCand.metric : 0.0, 0, 'g', 10)
                        .arg(pr.durationMs));
            } else {
                ++m_state.counterproofFailedCount;
                m_archive.recordCandidate(finalCand);
                appendEvent(QStringLiteral("research.counterproof_failed"), QJsonObject{
                    { QStringLiteral("epoch"), epoch },
                    { QStringLiteral("island"), island },
                    { QStringLiteral("candidate_id"), finalCand.candidateId },
                    { QStringLiteral("rev"), finalCand.rev },
                    { QStringLiteral("reason"), finalCand.counterproofReason },
                    { QStringLiteral("duration_ms"), double(pr.durationMs) },
                });
                say(QStringLiteral("  [contraprova REJEITADA] %1: %2")
                        .arg(finalCand.candidateId, finalCand.counterproofReason.left(180)));
            }

            const IslandStats afterIsl = m_archive.islandStats(island);
            const bool islImproved = pr.ok() && afterIsl.bestMetric
                                     && (!beforeIsl.bestMetric || m_archive.isBetter(*afterIsl.bestMetric, *beforeIsl.bestMetric));
            m_archive.markEpochComplete(island, islImproved);
            const int resetIdx = m_archive.maybeResetWeakestIsland(epoch, m_cfg.resetIslandEvery, rawCand.paperTactic);
            if (resetIdx >= 0) {
                ++m_state.islandResets;
                appendEvent(QStringLiteral("research.island_reset"), QJsonObject{
                    { QStringLiteral("epoch"), epoch },
                    { QStringLiteral("island"), resetIdx },
                    { QStringLiteral("seed_rev"), m_archive.globalBestRev() },
                });
            }
            appendEvent(QStringLiteral("research.epoch_finished"), QJsonObject{
                { QStringLiteral("epoch"), epoch },
                { QStringLiteral("island"), island },
                {"usage", m_epochUsage}, {"wall_ms", nowMs() - m_epochStartedMs},
                {"tokens", m_epochUsage.value("total_tokens")}, {"counterproof_ms", pr.durationMs},
                { QStringLiteral("improved"), islImproved },
                { QStringLiteral("counterproof_passed"), pr.ok() },
                { QStringLiteral("best_proven_metric"), m_state.bestProvenMetric ? QJsonValue(*m_state.bestProvenMetric) : QJsonValue() },
            });
            m_epochInFlight = false;
            if (!saveAll())
                return;

            if (m_stopRequested) {
                finish(QStringLiteral("stopped"), QStringLiteral("parado pelo usuario"), ExitStopped);
                return;
            }
            if (m_cfg.base.rsi.stopOnGoal && m_state.bestProvenMetric && targetMet(*m_state.bestProvenMetric)) {
                finish(QStringLiteral("goal_met"),
                       QStringLiteral("Meta cientifica atingida e comprovada pela contraprova (%1 vs alvo %2).")
                           .arg(*m_state.bestProvenMetric, 0, 'g', 10)
                           .arg(*m_cfg.base.metricTarget, 0, 'g', 10),
                       ExitGoalMet);
                return;
            }
            QTimer::singleShot(0, this, &ResearchLoop::startNextEpoch);
        });
    });
}

void ResearchLoop::finish(const QString &status, const QString &reason, int exitCode)
{
    if (m_finished)
        return;
    m_finished = true;
    m_deadlineTimer.stop();
    m_heartbeat.stop();
    m_sharedPool.shutdownAll();
    auto slotsToRelease = std::exchange(m_sharedIdleSlots, {});
    // Unpublished epoch changes must be replayed from its child run, never counted twice.
    if (m_epochInFlight && !m_storageFailed && !restore(nullptr))
        m_storageFailed = true;
    m_state.status = status;
    m_state.stopReason = reason;
    appendEvent(QStringLiteral("research.run_finished"), QJsonObject{
        { QStringLiteral("status"), status },
        { QStringLiteral("reason"), reason },
        { QStringLiteral("exit_code"), exitCode },
        { QStringLiteral("epochs"), m_state.epoch },
        { QStringLiteral("best_proven_metric"), m_state.bestProvenMetric ? QJsonValue(*m_state.bestProvenMetric) : QJsonValue() },
        { QStringLiteral("best_proven_rev"), m_state.bestProvenRev },
    });
    if (!saveAll())
        exitCode = ExitFailed;
    const QString repoRoot = m_state.repoRoot;
    const QString slotsRoot = m_runDir + QStringLiteral("/workspaces");
    const QString holding = m_runDir + QStringLiteral("/kept");
    if (slotsToRelease.isEmpty() && repoRoot.isEmpty()) {
        if (m_lock)
            m_lock->unlock();
        say(QStringLiteral("Pesquisa %1 encerrada (%2): %3").arg(m_state.runId, status, reason));
        emit finished(exitCode);
        return;
    }
    util::runInWorker(this, [slotsToRelease = std::move(slotsToRelease), repoRoot, slotsRoot, holding]() mutable {
        for (auto it = slotsToRelease.cbegin(); it != slotsToRelease.cend(); ++it)
            workspace::releaseSlot(it.value(), QString());
        slotsToRelease.clear();
        if (!repoRoot.isEmpty()) {
            const QString folder = workspace::slotFolder(slotsRoot, repoRoot);
            QString why;
            for (const QFileInfo &s : QDir(folder).entryInfoList({ QStringLiteral("zabot-slot-*") }, QDir::Dirs | QDir::NoDotAndDotDot))
                workspace::discardIdleSlot(s.absoluteFilePath(), holding, &why);
        }
        return 0;
    }, [this, status, reason, exitCode](int) {
        if (m_lock)
            m_lock->unlock();
        say(QStringLiteral("Pesquisa %1 encerrada (%2): %3").arg(m_state.runId, status, reason));
        emit finished(exitCode);
    });
}

} // namespace zabot::research
