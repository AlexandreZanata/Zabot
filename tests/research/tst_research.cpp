#include <QtTest/QtTest>

#include "../../src/core/goals/Sandbox.h"
#include "../../src/core/hub/HubServer.h"
#include "../../src/core/research/PaperCatalog.h"
#include "../../src/core/research/ProgramArchive.h"
#include "../../src/core/research/ProofEngine.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

using namespace zabot::research;
using zabot::goals::Direction;

class TstResearch : public QObject
{
    Q_OBJECT
private slots:
    void paperCatalogBuiltinsAndFilters()
    {
        const QList<ResearchPaper> all = PaperCatalog::builtinPapers();
        QVERIFY(all.size() >= 7);
        QStringList ids;
        for (const ResearchPaper &p : all) {
            ids.append(p.id);
            QVERIFY(!p.title.isEmpty());
            QVERIFY(!p.arxivOrDoi.isEmpty());
            QVERIFY(!p.promptTactics.isEmpty());
            QVERIFY(p.year >= 2018);
        }
        for (const char *expected : { "funsearch", "alphaevolve", "alphatensor", "alphadev", "alphazero", "alphageometry2", "alphaproof", "score" })
            QVERIFY2(ids.contains(QLatin1String(expected)), expected);

        const QList<ResearchPaper> crypto = PaperCatalog::filterByDomain(all, QStringLiteral("criptografia"));
        QVERIFY(!crypto.isEmpty());
        const QList<ResearchPaper> picked = PaperCatalog::selectPapers(all, { QStringLiteral("funsearch"), QStringLiteral("alphatensor") }, QStringLiteral("ai"));
        QCOMPARE(picked.size(), 2);
        QCOMPARE(picked.at(0).id, QStringLiteral("funsearch"));
        QCOMPARE(picked.at(1).id, QStringLiteral("alphatensor"));

        QCOMPARE(PaperCatalog::unknownPaperIds(all, { QStringLiteral("funsearch"), QStringLiteral(" typo-paper ") }),
                 QStringList{ QStringLiteral("typo-paper") });
        QVERIFY(PaperCatalog::unknownPaperIds(all, { QStringLiteral("funsearch") }).isEmpty());

        const QString rendered = PaperCatalog::renderPromptSection(picked, QStringLiteral("math"));
        QVERIFY(rendered.contains(QStringLiteral("FunSearch")));
        QVERIFY(rendered.contains(QStringLiteral("AlphaTensor")));

        QTemporaryDir td;
        const QString customPath = td.filePath(QStringLiteral("papers.json"));
        QFile f(customPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QJsonDocument(QJsonArray{
            QJsonObject{
                { QStringLiteral("id"), QStringLiteral("custom-rsi") },
                { QStringLiteral("title"), QStringLiteral("Custom RSI Method") },
                { QStringLiteral("venue"), QStringLiteral("Preprint") },
                { QStringLiteral("year"), 2026 },
                { QStringLiteral("domains"), QJsonArray{ QStringLiteral("ai") } },
                { QStringLiteral("prompt_tactics"), QJsonArray{ QStringLiteral("Explorar mutacoes curtas.") } },
            }
        }).toJson());
        f.close();
        QString err;
        const QList<ResearchPaper> extra = PaperCatalog::loadCustomPapers(customPath, &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(extra.size(), 1);
        QCOMPARE(extra.first().id, QStringLiteral("custom-rsi"));
    }

    void programArchiveIslandsMapElitesAndPersistence()
    {
        ProgramArchive ar(3, Direction::Minimize);
        ar.setBaseline(QStringLiteral("base000"), 100.0);
        QCOMPARE(ar.baseRevForIsland(0), QStringLiteral("base000"));
        QVERIFY(ar.globalBestMetric().has_value());
        QCOMPARE(*ar.globalBestMetric(), 100.0);

        // Unverified / counterproof-failed candidate MUST NOT become global best!
        CandidateEntry cheat;
        cheat.candidateId = QStringLiteral("cheat-1");
        cheat.island = 0;
        cheat.epoch = 1;
        cheat.rev = QStringLiteral("rev-cheat");
        cheat.paperTactic = QStringLiteral("alphaevolve");
        cheat.complexityBucket = QStringLiteral("compact");
        cheat.metric = 10.0;
        cheat.verified = true;
        cheat.counterproofPassed = false;
        cheat.counterproofReason = QStringLiteral("hardcoded lookup table rejected");
        QVERIFY(!ar.recordCandidate(cheat));
        QCOMPARE(*ar.globalBestMetric(), 100.0);
        QCOMPARE(ar.failures().size(), 1);

        // Island 0 valid proven candidate improves global best.
        CandidateEntry good0;
        good0.candidateId = QStringLiteral("good-0");
        good0.island = 0;
        good0.epoch = 2;
        good0.rev = QStringLiteral("rev-good-0");
        good0.paperTactic = QStringLiteral("funsearch");
        good0.complexityBucket = QStringLiteral("compact");
        good0.metric = 42.0;
        good0.verified = true;
        good0.counterproofPassed = true;
        good0.summary = QStringLiteral("compact wheel");
        QVERIFY(ar.recordCandidate(good0));
        QCOMPARE(*ar.globalBestMetric(), 42.0);
        QCOMPARE(ar.globalBestRev(), QStringLiteral("rev-good-0"));
        QCOMPARE(ar.baseRevForIsland(0), QStringLiteral("rev-good-0"));
        QCOMPARE(ar.baseRevForIsland(1), QStringLiteral("base000"));

        // Island 1 sampling sees island 0 elite via SKEST cross-island sharing and the failure lesson.
        const InspirationPack pack = ar.sampleInspirations(1, 3, 4, 12345);
        QCOMPARE(pack.skestShared.size(), 1);
        QCOMPARE(pack.skestShared.first().candidateId, QStringLiteral("good-0"));
        QCOMPARE(pack.failures.size(), 1);
        QVERIFY(pack.failures.first().reason.contains(QStringLiteral("lookup table")));

        // Mark stagnation and reset weakest island (not island 0 holding global best).
        ar.markEpochComplete(1, false);
        ar.markEpochComplete(1, false);
        const int resetIdx = ar.maybeResetWeakestIsland(4, 4, QStringLiteral("alphatensor"));
        QVERIFY(resetIdx == 1 || resetIdx == 2);
        QCOMPARE(ar.islandStats(resetIdx).bestRev, QStringLiteral("rev-good-0"));
        QCOMPARE(ar.islandStats(resetIdx).resets, 1);

        // Atomic JSON save/load round-trip.
        QTemporaryDir td;
        const QString path = td.filePath(QStringLiteral("archive.json"));
        QString err;
        QVERIFY2(ar.save(path, &err), qPrintable(err));
        const auto loaded = ProgramArchive::load(path, &err);
        QVERIFY2(loaded.has_value(), qPrintable(err));
        QCOMPARE(loaded->numIslands(), 3);
        QCOMPARE(*loaded->globalBestMetric(), 42.0);
        QCOMPARE(loaded->globalBestRev(), QStringLiteral("rev-good-0"));
        QCOMPARE(loaded->cellCount(), ar.cellCount());
        QCOMPARE(loaded->allCandidates().size(), ar.allCandidates().size());
    }

    void proofEngineStatisticalVerdicts()
    {
        // Clear improvement (minimize).
        const ProofReport imp = ProofEngine::compareSeries(
            { 100.0, 98.0, 102.0, 101.0, 99.0, 103.0 },
            { 40.0, 42.0, 39.0, 41.0, 38.0, 43.0 },
            Direction::Minimize, 1.0, 1.0, 0.05, 5000, 7ULL);
        QCOMPARE(imp.verdict, QStringLiteral("proven_improvement"));
        QVERIFY(imp.relativeImprovementPct > 50.0);
        QVERIFY(imp.cliffsDelta > 0.9);
        QVERIFY(imp.pValuePermutation < 0.05);
        QVERIFY(imp.ci95Low > 0.0);

        // Determinism check.
        const ProofReport imp2 = ProofEngine::compareSeries(
            { 100.0, 98.0, 102.0, 101.0, 99.0, 103.0 },
            { 40.0, 42.0, 39.0, 41.0, 38.0, 43.0 },
            Direction::Minimize, 1.0, 1.0, 0.05, 5000, 7ULL);
        QCOMPARE(imp.pValuePermutation, imp2.pValuePermutation);
        QCOMPARE(imp.ci95Low, imp2.ci95Low);

        // Counterproof falsification MUST override apparent metric gain!
        const ProofReport falsified = ProofEngine::compareSeries(
            { 100.0, 98.0, 102.0, 101.0, 99.0 },
            { 10.0, 11.0, 9.0, 10.0, 12.0 },
            Direction::Minimize, 1.0, 0.6, 0.05, 2000, 7ULL);
        QCOMPARE(falsified.verdict, QStringLiteral("counterproof_falsified"));

        // Clear regression (maximize).
        const ProofReport reg = ProofEngine::compareSeries(
            { 80.0, 82.0, 79.0, 81.0, 83.0 },
            { 50.0, 52.0, 49.0, 51.0, 48.0 },
            Direction::Maximize, 1.0, 1.0, 0.05, 2000, 7ULL);
        QCOMPARE(reg.verdict, QStringLiteral("regression"));
        QVERIFY(reg.cliffsDelta < -0.9);

        // Flat / noise.
        const ProofReport flat = ProofEngine::compareSeries(
            { 10.0, 11.0, 9.0, 10.0, 11.0 },
            { 10.1, 10.8, 9.2, 9.9, 11.1 },
            Direction::Minimize, 1.0, 1.0, 0.05, 2000, 7ULL);
        QCOMPARE(flat.verdict, QStringLiteral("no_significant_change"));
    }

    void proofEngineRequiresExplicitPairedMode()
    {
        // Equal n but independent groups: default must be unpaired pooled permutation, not paired sign-flip.
        const QList<double> base{ 100.0, 200.0, 300.0, 400.0, 500.0 };
        const QList<double> cand{ 90.0, 190.0, 290.0, 390.0, 490.0 };
        const ProofReport unpaired = ProofEngine::compareSeries(
            base, cand, Direction::Minimize, 1.0, 1.0, 0.05, 4000, 7ULL);
        const ProofReport paired = ProofEngine::compareSeries(
            base, cand, Direction::Minimize, 1.0, 1.0, 0.05, 4000, 7ULL, true);
        QVERIFY2(unpaired.pValuePermutation > paired.pValuePermutation,
                 qPrintable(QStringLiteral("unpaired p=%1 paired p=%2")
                                    .arg(unpaired.pValuePermutation).arg(paired.pValuePermutation)));
        QVERIFY(unpaired.verdict != QStringLiteral("proven_improvement"));
        QCOMPARE(paired.verdict, QStringLiteral("proven_improvement"));
    }

    void hubServerLongSocketPathFallback()
    {
        // Linux sockaddr_un.sun_path holds 108 bytes including NUL terminator.
        const QString longPath = QStringLiteral("/tmp/") + QString(120, QLatin1Char('a')) + QStringLiteral("/hub.sock");
        zabot::hub::HubServer hub;
        QString err;
        QVERIFY2(hub.start(longPath, false, &err), qPrintable(err));
        QVERIFY(!hub.socketPath().isEmpty());
        QVERIFY(hub.socketPath().toUtf8().size() < 108);
        QVERIFY(hub.socketPath().startsWith(QStringLiteral("/tmp/zh-")));
        const QString bound = hub.socketPath();
        hub.stop();
        QVERIFY(!QFileInfo::exists(bound));
    }

    void sandboxDeduplicatesMounts()
    {
        if (!zabot::goals::sandbox::available())
            QSKIP("bwrap not available");
        zabot::goals::SandboxPolicy pol;
        pol.enabled = true;
        pol.hideHome = true;
        pol.toolchains = true;
        pol.useZabotSandbox = true;
        pol.cwd = QStringLiteral("/tmp");
        pol.writable << QStringLiteral("/tmp") << QStringLiteral("/tmp");
        pol.readable << QStringLiteral("/etc") << QStringLiteral("/etc") << QStringLiteral("/etc");
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        QString prog = QStringLiteral("/bin/true");
        QStringList args;
        zabot::goals::sandbox::wrap(pol, env, &prog, &args);
        // Count occurrences of repeated --ro-bind-try /etc /etc and --rw /tmp.
        int etcBindCount = 0;
        int tmpRwCount = 0;
        for (int i = 0; i + 1 < args.size(); ++i) {
            if (args.at(i) == QLatin1String("--ro-bind-try") && args.at(i + 1) == QLatin1String("/etc"))
                ++etcBindCount;
            if (args.at(i) == QLatin1String("--rw") && args.at(i + 1) == QLatin1String("/tmp"))
                ++tmpRwCount;
        }
        QCOMPARE(etcBindCount, 1);
        QCOMPARE(tmpRwCount, 1);
    }

    void recordFailureSurfacesWorkerTimeoutLesson()
    {
        ProgramArchive ar(2, Direction::Minimize);
        ar.setBaseline(QStringLiteral("base111"), 590.0);
        FailureLesson fl;
        fl.island = 0;
        fl.epoch = 1;
        fl.candidateId = QStringLiteral("e1-t1");
        fl.paperTactic = QStringLiteral("alphadev:minimal_instruction_kernels");
        fl.stage = QStringLiteral("worker_timeout");
        fl.reason = QStringLiteral("timeout em busca exaustiva — use solucao mais direta");
        ar.recordFailure(fl);
        const InspirationPack pack = ar.sampleInspirations(1, 2, 4, 42ULL);
        QCOMPARE(pack.failures.size(), 1);
        QCOMPARE(pack.failures.first().stage, QStringLiteral("worker_timeout"));
        QVERIFY(pack.failures.first().reason.contains(QStringLiteral("timeout")));
    }

    void alphaDevTacticsAvoidExhaustiveWorkerSearch()
    {
        const QList<ResearchPaper> picked = PaperCatalog::selectPapers(
            PaperCatalog::builtinPapers(), { QStringLiteral("alphadev") }, QStringLiteral("algorithms"));
        QCOMPARE(picked.size(), 1);
        const QString joined = picked.first().promptTactics.join(QLatin1Char(' '));
        QVERIFY(!joined.contains(QStringLiteral("Valide exaustivamente")));
        QVERIFY(joined.contains(QStringLiteral("Estagio 3")));
    }
};

QTEST_MAIN(TstResearch)
#include "tst_research.moc"
