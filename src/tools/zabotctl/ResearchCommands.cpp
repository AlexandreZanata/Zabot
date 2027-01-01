#include "../../core/goals/RunSupport.h"
#include "ResearchCommands.h"

#include "../../core/goals/GoalSpec.h"
#include "../../core/orchestrator/OrchestratorConfig.h"
#include "../../core/research/PaperCatalog.h"
#include "../../core/research/ProgramArchive.h"
#include "../../core/research/ProofEngine.h"
#include "../../core/research/ResearchLoop.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTextStream>

#include <csignal>
#include <QSocketNotifier>
#include <fcntl.h>
#include <unistd.h>

namespace zabot::ctl {

namespace {

QTextStream &out() { static QTextStream s(stdout); return s; }
QTextStream &err() { static QTextStream s(stderr); return s; }

bool takeFlag(QStringList &args, const QString &flag)
{
    const int i = args.indexOf(flag);
    if (i < 0)
        return false;
    args.removeAt(i);
    return true;
}

QString optionValue(QStringList &args, const QString &name)
{
    const int i = args.indexOf(name);
    if (i < 0 || i + 1 >= args.size())
        return QString();
    const QString v = args.at(i + 1);
    args.removeAt(i + 1);
    args.removeAt(i);
    return v;
}

QStringList optionValues(QStringList &args, const QString &name)
{
    QStringList outList;
    for (;;) {
        const int i = args.indexOf(name);
        if (i < 0 || i + 1 >= args.size())
            break;
        outList.append(args.at(i + 1));
        args.removeAt(i + 1);
        args.removeAt(i);
    }
    return outList;
}

int researchUsage(int code)
{
    QTextStream &s = (code == 0) ? out() : err();
    s << "Uso (modulo de pesquisa cientifica RSI — ADR-0028):\n"
         "  zabotctl research papers [--domain math|ai|crypto|algorithms|general] [--papers-file F] [--json]\n"
         "  zabotctl research start --project DIR --goal TEXTO --pool SPEC ... --metric-cmd CMD --metric-pattern REGEX\n"
         "      [--config ARQUIVO_JSON] [--domain math|ai|crypto|algorithms|general] [--direction minimize|maximize] [--target N]\n"
         "      [--verify-cmd CMD] [--counterproof-cmd CMD] [--counterproof-timeout S] [--smoke-cmd CMD]\n"
         "      [--protected PATH,...] [--islands N] [--waves-per-epoch N] [--max-waves N] [--max-epochs N]\n"
         "      [--reset-every N] [--papers ID,...] [--papers-file F] [--auto-profile PERFIL]\n"
         "      [--max-concurrent N] [--turn-timeout S] [--max-hours H] [--samples N] [--confirm-samples N]\n"
         "      [--min-delta N] [--run-id ID] [--accept-unsandboxed]\n"
         "  zabotctl research status [<run_id>] [--json]\n"
         "  zabotctl research archive <run_id> [--json]\n"
         "  zabotctl research resume <run_id> [--accept-unsandboxed]\n"
         "  zabotctl research pause|stop <run_id> [--reason TEXTO]\n"
         "  zabotctl research prove (--baseline V1,V2,... | --baseline-file F) (--candidate V1,V2,... | --candidate-file F) [--paired]\n"
         "      [--direction minimize|maximize] [--baseline-counterproof P/T] [--candidate-counterproof P/T]\n"
         "      [--alpha A] [--permutations N] [--json]\n";
    return code;
}

QList<double> parseDoubleList(const QString &csv, bool *ok)
{
    QList<double> outVals;
    *ok = true;
    for (const QString &tok : csv.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        bool oneOk = false;
        const double v = tok.trimmed().toDouble(&oneOk);
        if (!oneOk) {
            *ok = false;
            return {};
        }
        outVals.append(v);
    }
    return outVals;
}

QList<double> loadDoubleFile(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Nao foi possivel abrir %1.").arg(path);
        return {};
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isArray()) {
        if (error)
            *error = QStringLiteral("Arquivo %1 deve conter um array JSON de numeros.").arg(path);
        return {};
    }
    QList<double> vals;
    for (const QJsonValue &v : doc.array()) {
        if (!v.isDouble()) {
            if (error)
                *error = QStringLiteral("Elemento nao numerico em %1.").arg(path);
            return {};
        }
        vals.append(v.toDouble());
    }
    return vals;
}

double parsePassRatio(const QString &spec, bool *ok)
{
    *ok = true;
    if (spec.isEmpty())
        return 1.0;
    const QStringList parts = spec.split(QLatin1Char('/'));
    if (parts.size() == 2) {
        bool okA = false, okB = false;
        const double a = parts[0].trimmed().toDouble(&okA);
        const double b = parts[1].trimmed().toDouble(&okB);
        if (okA && okB && b > 0.0)
            return qBound(0.0, a / b, 1.0);
        *ok = false;
        return 0.0;
    }
    bool okOne = false;
    const double v = spec.trimmed().toDouble(&okOne);
    if (okOne)
        return qBound(0.0, v, 1.0);
    *ok = false;
    return 0.0;
}

static volatile std::sig_atomic_t signalFd = -1;
static void onResearchSignal(int)
{
    const int saved = errno;
    if (signalFd >= 0) {
        [[maybe_unused]] const auto n = ::write(signalFd, "s", 1);
    }
    errno = saved;
}

int cmdPapers(QStringList args)
{
    const bool json = takeFlag(args, QStringLiteral("--json"));
    const QString domain = optionValue(args, QStringLiteral("--domain"));
    const QString papersFile = optionValue(args, QStringLiteral("--papers-file"));
    if (!args.isEmpty())
        return researchUsage(1);

    QList<research::ResearchPaper> catalog = research::PaperCatalog::builtinPapers();
    if (!papersFile.isEmpty()) {
        QString loadErr;
        const QList<research::ResearchPaper> extra = research::PaperCatalog::loadCustomPapers(papersFile, &loadErr);
        if (!loadErr.isEmpty()) {
            err() << loadErr << "\n";
            return 1;
        }
        catalog.append(extra);
    }
    const QList<research::ResearchPaper> selected = research::PaperCatalog::filterByDomain(catalog, domain);
    if (json) {
        QJsonArray arr;
        for (const research::ResearchPaper &p : selected)
            arr.append(p.toJson());
        out() << QJsonDocument(QJsonObject{
            { QStringLiteral("domain"), research::PaperCatalog::normalizeDomain(domain) },
            { QStringLiteral("papers"), arr },
        }).toJson(QJsonDocument::Indented);
        return 0;
    }
    out() << "Papers cientificos ativos (" << selected.size() << ", dominio="
          << research::PaperCatalog::normalizeDomain(domain) << "):\n";
    for (const research::ResearchPaper &p : selected) {
        out() << "  - " << p.id << " (" << p.venue << ", " << p.year << ", " << p.arxivOrDoi << "): "
              << p.title << "\n";
        out() << "      dominios: " << p.domains.join(QStringLiteral(", "))
              << " · mecanismos: " << p.mechanisms.join(QStringLiteral(", ")) << "\n";
    }
    return 0;
}

int runResearch(research::ResearchConfig rCfg, const QString &runIdOpt, bool resume)
{
    research::ResearchLoop::Options opts;
    opts.runId = runIdOpt;
    opts.resume = resume;
    opts.zabotctlPath = QCoreApplication::applicationFilePath();

    research::ResearchLoop loop(std::move(rCfg), std::move(opts));
    QObject::connect(&loop, &research::ResearchLoop::log, [](const QString &line) {
        out() << line << "\n";
        out().flush();
    });
    QObject::connect(&loop, &research::ResearchLoop::finished, [](int code) {
        QCoreApplication::exit(code);
    });
    int fds[2];
    if (::pipe2(fds, O_NONBLOCK | O_CLOEXEC) != 0) {
        err() << "Não foi possível preparar os sinais.\n";
        return 2;
    }
    QSocketNotifier notifier(fds[0], QSocketNotifier::Read);
    QObject::connect(&notifier, &QSocketNotifier::activated, &loop, [&loop, &notifier]() {
        notifier.setEnabled(false);
        loop.requestStop(QStringLiteral("Sinal do sistema."));
    });
    signalFd = fds[1];
    std::signal(SIGINT, onResearchSignal);
    std::signal(SIGTERM, onResearchSignal);

    const auto closePipe = [&]() {
        signalFd = -1;
        notifier.setEnabled(false);
        ::close(fds[0]);
        ::close(fds[1]);
    };
    QString startErr;
    if (!loop.start(&startErr)) {
        closePipe();
        err() << startErr << "\n";
        return research::ResearchLoop::ExitSetupFailed;
    }
    out() << "run_id: " << loop.runId() << "\n"
          << "dados: " << loop.runDir() << "\n";
    out().flush();
    const int rc = QCoreApplication::exec();
    closePipe();
    return rc;
}

int cmdStart(QStringList args)
{
    const bool accept = takeFlag(args, QStringLiteral("--accept-unsandboxed"));
    const QString configOpt = optionValue(args, QStringLiteral("--config"));
    const QString projectOpt = optionValue(args, QStringLiteral("--project"));
    const QString goalOpt = optionValue(args, QStringLiteral("--goal"));
    const QString domainOpt = optionValue(args, QStringLiteral("--domain"));
    const QStringList poolOpts = optionValues(args, QStringLiteral("--pool"));
    const QString metricCmd = optionValue(args, QStringLiteral("--metric-cmd"));
    const QString metricPattern = optionValue(args, QStringLiteral("--metric-pattern"));
    const QString directionOpt = optionValue(args, QStringLiteral("--direction"));
    const QString targetOpt = optionValue(args, QStringLiteral("--target"));
    const QString verifyCmd = optionValue(args, QStringLiteral("--verify-cmd"));
    const QString counterproofCmd = optionValue(args, QStringLiteral("--counterproof-cmd"));
    const QString counterproofTimeoutOpt = optionValue(args, QStringLiteral("--counterproof-timeout"));
    const QString smokeCmd = optionValue(args, QStringLiteral("--smoke-cmd"));
    const QStringList protectedOpts = optionValues(args, QStringLiteral("--protected"));
    const QString islandsOpt = optionValue(args, QStringLiteral("--islands"));
    const QString wavesPerEpochOpt = optionValue(args, QStringLiteral("--waves-per-epoch"));
    const QString maxWavesOpt = optionValue(args, QStringLiteral("--max-waves"));
    const QString maxEpochsOpt = optionValue(args, QStringLiteral("--max-epochs"));
    const QString resetEveryOpt = optionValue(args, QStringLiteral("--reset-every"));
    const QString papersOpt = optionValue(args, QStringLiteral("--papers"));
    const QString papersFile = optionValue(args, QStringLiteral("--papers-file"));
    const QString autoProfileOpt = optionValue(args, QStringLiteral("--auto-profile"));
    const QString maxConcurrentOpt = optionValue(args, QStringLiteral("--max-concurrent"));
    const QString turnTimeoutOpt = optionValue(args, QStringLiteral("--turn-timeout"));
    const QString maxHoursOpt = optionValue(args, QStringLiteral("--max-hours"));
    const QString samplesOpt = optionValue(args, QStringLiteral("--samples"));
    const QString confirmSamplesOpt = optionValue(args, QStringLiteral("--confirm-samples"));
    const QString minDeltaOpt = optionValue(args, QStringLiteral("--min-delta"));
    const QString runIdOpt = optionValue(args, QStringLiteral("--run-id"));

    if (!args.isEmpty() || projectOpt.isEmpty() || goalOpt.isEmpty() || poolOpts.isEmpty()
        || metricCmd.isEmpty() || metricPattern.isEmpty()) {
        err() << "Parametros obrigatorios: --project, --goal, --pool, --metric-cmd, --metric-pattern.\n";
        return researchUsage(1);
    }

    QJsonObject docObj;
    if (!configOpt.isEmpty()) {
        QFile cf(configOpt);
        if (!cf.open(QIODevice::ReadOnly)) {
            err() << "Nao foi possivel abrir --config " << configOpt << ".\n";
            return 1;
        }
        QJsonParseError pe;
        const QJsonDocument cdoc = QJsonDocument::fromJson(cf.readAll(), &pe);
        if (pe.error != QJsonParseError::NoError || !cdoc.isObject()) {
            err() << "JSON invalido em --config " << configOpt << ".\n";
            return 1;
        }
        docObj = cdoc.object();
    }
    docObj.insert(QStringLiteral("name"), QStringLiteral("research-") + research::PaperCatalog::normalizeDomain(domainOpt));
    docObj.insert(QStringLiteral("project"), QFileInfo(projectOpt).absoluteFilePath());
    docObj.insert(QStringLiteral("goal"), goalOpt);

    QJsonArray poolArr;
    for (const QString &p : poolOpts)
        poolArr.append(p);
    docObj.insert(QStringLiteral("pool"), poolArr);

    QJsonObject mo;
    mo.insert(QStringLiteral("command"), metricCmd);
    mo.insert(QStringLiteral("pattern"), metricPattern);
    mo.insert(QStringLiteral("direction"), directionOpt.isEmpty() ? QStringLiteral("minimize") : directionOpt);
    if (!targetOpt.isEmpty())
        mo.insert(QStringLiteral("target"), targetOpt.toDouble());
    docObj.insert(QStringLiteral("metric"), mo);

    if (!verifyCmd.isEmpty()) {
        auto verify = docObj.value("verify").toObject();
        verify.insert("command", verifyCmd);
        docObj.insert("verify", verify);
    }

    if (!autoProfileOpt.isEmpty()) {
        docObj.insert(QStringLiteral("auto"), QJsonObject{
            { QStringLiteral("enabled"), true },
            { QStringLiteral("profile"), autoProfileOpt },
        });
    }

    QJsonObject ro = docObj.value("rsi").toObject();
    ro.insert(QStringLiteral("enabled"), true);
    if (!samplesOpt.isEmpty()) ro.insert(QStringLiteral("samples"), samplesOpt.toInt());
    if (!confirmSamplesOpt.isEmpty()) ro.insert(QStringLiteral("confirm_samples"), confirmSamplesOpt.toInt());
    if (!minDeltaOpt.isEmpty()) ro.insert(QStringLiteral("min_delta"), minDeltaOpt.toDouble());
    if (!protectedOpts.isEmpty()) {
        QJsonArray pa;
        for (const QString &raw : protectedOpts) {
            for (const QString &p : raw.split(QLatin1Char(','), Qt::SkipEmptyParts))
                pa.append(p.trimmed());
        }
        ro.insert(QStringLiteral("protected_paths"), pa);
    }
    docObj.insert(QStringLiteral("rsi"), ro);

    QJsonObject lo = docObj.value("limits").toObject();
    if (!maxConcurrentOpt.isEmpty()) lo.insert(QStringLiteral("max_concurrent"), maxConcurrentOpt.toInt());
    if (!turnTimeoutOpt.isEmpty()) lo.insert(QStringLiteral("turn_timeout_s"), turnTimeoutOpt.toInt());
    if (!maxHoursOpt.isEmpty()) lo.insert(QStringLiteral("max_hours"), maxHoursOpt.toDouble());
    if (!lo.isEmpty())
        docObj.insert(QStringLiteral("limits"), lo);

    QStringList errors;
    auto baseCfg = orchestrator::loadOrchestratorConfigFromJson(docObj, QFileInfo(projectOpt).absoluteFilePath(), QString(), &errors);
    if (!baseCfg) {
        for (const QString &e : std::as_const(errors))
            err() << "  - " << e << "\n";
        return 1;
    }
    if (!baseCfg->sandboxEnabled() && !accept) {
        err() << "Recusado: este run de pesquisa ficaria sem sandbox. Instale o bubblewrap ou use --accept-unsandboxed.\n";
        return 1;
    }

    research::ResearchConfig rCfg;
    rCfg.base = std::move(*baseCfg);
    rCfg.domain = domainOpt.isEmpty() ? QStringLiteral("general") : domainOpt;
    if (!papersOpt.isEmpty()) {
        for (const QString &id : papersOpt.split(QLatin1Char(','), Qt::SkipEmptyParts))
            rCfg.paperIds.append(id.trimmed());
    }
    rCfg.customPapersPath = papersFile.isEmpty() ? QString() : QFileInfo(papersFile).absoluteFilePath();
    if (!islandsOpt.isEmpty()) rCfg.numIslands = qMax(1, islandsOpt.toInt());
    if (!wavesPerEpochOpt.isEmpty()) rCfg.wavesPerEpoch = qMax(1, wavesPerEpochOpt.toInt());
    if (!maxEpochsOpt.isEmpty())
        rCfg.maxEpochs = qMax(0, maxEpochsOpt.toInt());
    else if (!maxWavesOpt.isEmpty())
        rCfg.maxEpochs = qMax(1, (maxWavesOpt.toInt() + rCfg.wavesPerEpoch - 1) / rCfg.wavesPerEpoch);
    if (!resetEveryOpt.isEmpty()) rCfg.resetIslandEvery = qMax(0, resetEveryOpt.toInt());
    rCfg.counterproofCommand = counterproofCmd;
    if (!counterproofTimeoutOpt.isEmpty()) rCfg.counterproofTimeoutS = qBound(10, counterproofTimeoutOpt.toInt(), 604800);
    rCfg.smokeCommand = smokeCmd;

    rCfg.snapshot = docObj;
    return runResearch(std::move(rCfg), runIdOpt, false);
}

int cmdResume(QStringList args)
{
    const bool accept = takeFlag(args, "--accept-unsandboxed");
    if (args.size() != 1 || !runs::validId(args.first()))
        return researchUsage(1);
    const auto dir = research::researchRunsRoot() + '/' + args.first();
    const auto config = runs::readJson(dir + "/checkpoint.json").value("config").toObject();
    research::ResearchConfig cfg;
    cfg.snapshot = config.value("orchestrator").toObject();
    QStringList errors;
    auto base = orchestrator::loadOrchestratorConfigFromJson(cfg.snapshot, config.value("project_path").toString(), {}, &errors);
    if (!base || cfg.snapshot.isEmpty() || (!base->sandboxEnabled() && !accept)) {
        err() << "Configuração de retomada inválida ou sandbox indisponível.\n";
        return 2;
    }
    cfg.base = std::move(*base);
    cfg.domain = config.value("domain").toString();
    for (const auto &v : config.value("paper_ids").toArray())
        cfg.paperIds.append(v.toString());
    cfg.customPapersPath = config.value("custom_papers_path").toString();
    cfg.numIslands = config.value("num_islands").toInt();
    cfg.wavesPerEpoch = config.value("waves_per_epoch").toInt();
    cfg.maxEpochs = config.value("max_epochs").toInt();
    cfg.resetIslandEvery = config.value("reset_island_every").toInt();
    cfg.counterproofCommand = config.value("counterproof_command").toString();
    cfg.counterproofTimeoutS = config.value("counterproof_timeout_s").toInt();
    cfg.smokeCommand = config.value("smoke_command").toString();
    return runResearch(std::move(cfg), args.first(), true);
}

int cmdStatus(QStringList args)
{
    const bool json = takeFlag(args, QStringLiteral("--json"));
    if (args.size() > 1)
        return researchUsage(1);
    const QString root = research::researchRunsRoot();
    if (args.isEmpty()) {
        const QStringList ids = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
        if (json) {
            QJsonArray arr;
            for (const QString &id : ids) {
                if (const auto s = research::ResearchLoop::loadState(root + QLatin1Char('/') + id))
                    arr.append(s->toJson());
            }
            out() << QJsonDocument(arr).toJson(QJsonDocument::Indented);
            return 0;
        }
        bool any = false;
        for (const QString &id : ids) {
            if (const auto s = research::ResearchLoop::loadState(root + QLatin1Char('/') + id)) {
                any = true;
                out() << s->runId << "\t" << s->domain << "\t" << s->status
                      << "\tepocas=" << s->epoch
                      << "\tmelhor=" << (s->bestProvenMetric ? QString::number(*s->bestProvenMetric, 'g', 10) : QStringLiteral("—"))
                      << "\tcontraprova=" << s->counterproofPassedCount << "/" << (s->counterproofPassedCount + s->counterproofFailedCount)
                      << "\n";
            }
        }
        if (!any)
            out() << "Nenhum run de pesquisa em " << root << ".\n";
        return 0;
    }
    const QString dir = QFileInfo(args.first()).isAbsolute() ? args.first() : (root + QLatin1Char('/') + args.first());
    const auto s = research::ResearchLoop::loadState(dir);
    if (!s) {
        err() << "Run de pesquisa " << args.first() << " nao encontrado.\n";
        return 1;
    }
    if (json) {
        out() << QJsonDocument(runs::liveStatus(dir, s->toJson())).toJson(QJsonDocument::Indented);
        return 0;
    }
    out() << "run_id: " << s->runId << "\n"
          << "  dominio: " << s->domain << " · estado: " << s->status
          << (s->stopReason.isEmpty() ? QString() : QStringLiteral(" — ") + s->stopReason) << "\n"
          << "  epocas: " << s->epoch << " · ondas totais: " << s->totalWaves << " · resets de ilha: " << s->islandResets << "\n"
          << "  baseline: " << (s->baselineMetric ? QString::number(*s->baselineMetric, 'g', 10) : QStringLiteral("—"))
          << " · melhor comprovada: " << (s->bestProvenMetric ? QString::number(*s->bestProvenMetric, 'g', 10) : QStringLiteral("—")) << "\n"
          << "  contraprova: " << s->counterproofPassedCount << " aprovadas / " << s->counterproofFailedCount << " rejeitadas\n"
          << "  papers: " << s->activePaperIds.join(QStringLiteral(", ")) << "\n"
          << "  dados: " << dir << "\n";
    return 0;
}

int cmdArchive(QStringList args)
{
    const bool json = takeFlag(args, QStringLiteral("--json"));
    if (args.size() != 1)
        return researchUsage(1);
    const QString dir = QFileInfo(args.first()).isAbsolute() ? args.first()
                                                             : (research::researchRunsRoot() + QLatin1Char('/') + args.first());
    QString loadErr;
    const auto ar = research::ProgramArchive::load(dir + QStringLiteral("/archive.json"), &loadErr);
    if (!ar) {
        err() << loadErr << "\n";
        return 1;
    }
    if (json) {
        out() << QJsonDocument(ar->toJson()).toJson(QJsonDocument::Indented);
        return 0;
    }
    out() << "Archive: " << args.first() << " (ilhas=" << ar->numIslands()
          << ", celulas MAP-Elites=" << ar->cellCount()
          << ", candidatas=" << ar->allCandidates().size()
          << ", falhas=" << ar->failures().size() << ")\n";
    for (const research::IslandStats &isl : ar->allIslandStats()) {
        out() << "  ilha " << (isl.island + 1) << ": candidatas=" << isl.candidates
              << " elites=" << isl.elites << " resets=" << isl.resets
              << " melhor=" << (isl.bestMetric ? QString::number(*isl.bestMetric, 'g', 10) : QStringLiteral("—")) << "\n";
    }
    return 0;
}

int cmdStop(QStringList args)
{
    const QString reason = optionValue(args, QStringLiteral("--reason"));
    if (args.size() != 1)
        return researchUsage(1);
    const QString dir = QFileInfo(args.first()).isAbsolute() ? args.first()
                                                             : (research::researchRunsRoot() + QLatin1Char('/') + args.first());
    if (!QFileInfo(dir).isDir() || QFileInfo(dir).isSymLink() || !research::ResearchLoop::loadState(dir)) {
        err() << "Run de pesquisa " << args.first() << " nao encontrado.\n";
        return 1;
    }
    QDir().mkpath(dir + QStringLiteral("/control"));
    QSaveFile f(dir + QStringLiteral("/control/stop"));
    if (!f.open(QIODevice::WriteOnly)) {
        err() << "Nao foi possivel gravar sinal de parada.\n";
        return 1;
    }
    f.write(QJsonDocument(QJsonObject{
        { QStringLiteral("reason"), reason.isEmpty() ? QStringLiteral("zabotctl research stop") : reason },
        { QStringLiteral("at_ms"), double(QDateTime::currentMSecsSinceEpoch()) },
    }).toJson(QJsonDocument::Compact));
    f.commit();
    out() << "Pedido de parada enviado ao run de pesquisa " << args.first() << ".\n";
    return 0;
}

int cmdProve(QStringList args)
{
    const bool json = takeFlag(args, QStringLiteral("--json"));
    const bool paired = takeFlag(args, QStringLiteral("--paired"));
    const QString baseCsv = optionValue(args, QStringLiteral("--baseline"));
    const QString baseFile = optionValue(args, QStringLiteral("--baseline-file"));
    const QString candCsv = optionValue(args, QStringLiteral("--candidate"));
    const QString candFile = optionValue(args, QStringLiteral("--candidate-file"));
    const QString dirStr = optionValue(args, QStringLiteral("--direction"));
    const QString baseCpStr = optionValue(args, QStringLiteral("--baseline-counterproof"));
    const QString candCpStr = optionValue(args, QStringLiteral("--candidate-counterproof"));
    const QString alphaOpt = optionValue(args, QStringLiteral("--alpha"));
    const QString permOpt = optionValue(args, QStringLiteral("--permutations"));
    if (!args.isEmpty())
        return researchUsage(1);

    QList<double> baseVals, candVals;
    bool ok = true;
    QString fileErr;
    if (!baseFile.isEmpty()) baseVals = loadDoubleFile(baseFile, &fileErr);
    else if (!baseCsv.isEmpty()) baseVals = parseDoubleList(baseCsv, &ok);
    if (!fileErr.isEmpty() || !ok || baseVals.isEmpty()) {
        err() << (fileErr.isEmpty() ? QStringLiteral("Lista --baseline invalida.") : fileErr) << "\n";
        return 1;
    }
    if (!candFile.isEmpty()) candVals = loadDoubleFile(candFile, &fileErr);
    else if (!candCsv.isEmpty()) candVals = parseDoubleList(candCsv, &ok);
    if (!fileErr.isEmpty() || !ok || candVals.isEmpty()) {
        err() << (fileErr.isEmpty() ? QStringLiteral("Lista --candidate invalida.") : fileErr) << "\n";
        return 1;
    }

    const auto dir = (dirStr.trimmed().toLower() == QLatin1String("maximize"))
                         ? goals::Direction::Maximize
                         : goals::Direction::Minimize;
    bool cpOk1 = true, cpOk2 = true;
    const double baseCp = parsePassRatio(baseCpStr, &cpOk1);
    const double candCp = parsePassRatio(candCpStr, &cpOk2);
    if (!cpOk1 || !cpOk2) {
        err() << "Formato invalido para --baseline-counterproof / --candidate-counterproof (use P/T ou 0..1).\n";
        return 1;
    }
    const double alpha = alphaOpt.isEmpty() ? 0.05 : alphaOpt.toDouble();
    const int perms = permOpt.isEmpty() ? 10000 : permOpt.toInt();

    const research::ProofReport report = research::ProofEngine::compareSeries(
        baseVals, candVals, dir, baseCp, candCp, alpha, perms, 20261231ULL, paired);
    if (json) {
        out() << QJsonDocument(report.toJson()).toJson(QJsonDocument::Indented);
        return 0;
    }
    out() << "Veredito: " << report.verdict << "\n"
          << "  " << report.summaryPtBr << "\n"
          << "  baseline: n=" << report.baseline.n << " media=" << report.baseline.mean
          << " mediana=" << report.baseline.median << " contraprova=" << (report.counterproofPassRateBaseline * 100.0) << "%\n"
          << "  candidato: n=" << report.candidate.n << " media=" << report.candidate.mean
          << " mediana=" << report.candidate.median << " contraprova=" << (report.counterproofPassRateCandidate * 100.0) << "%\n"
          << "  melhoria relativa: " << report.relativeImprovementPct << "% · p=" << report.pValuePermutation
          << " · Cliff's d=" << report.cliffsDelta << " · Cohen's d=" << report.cohensD
          << " · IC95% [" << report.ci95Low << ", " << report.ci95High << "]\n";
    return 0;
}

} // namespace

int runResearchCommand(QStringList args)
{
    if (args.isEmpty() || args.first() == QLatin1String("-h") || args.first() == QLatin1String("--help"))
        return researchUsage(args.isEmpty() ? 1 : 0);
    const QString sub = args.first();
    QStringList rest = args.mid(1);
    if (sub == QLatin1String("papers")) return cmdPapers(rest);
    if (sub == QLatin1String("start")) return cmdStart(rest);
    if (sub == QLatin1String("status")) return cmdStatus(rest);
    if (sub == QLatin1String("archive")) return cmdArchive(rest);
    if (sub == "pause" || sub == "stop") return cmdStop(rest);
    if (sub == "resume") return cmdResume(rest);
    if (sub == QLatin1String("prove")) return cmdProve(rest);
    return researchUsage(1);
}

} // namespace zabot::ctl
