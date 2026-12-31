#include "ProgramArchive.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <random>

namespace zabot::research {

QJsonObject CandidateEntry::toJson() const
{
    QJsonObject o{
        { QStringLiteral("candidate_id"), candidateId },
        { QStringLiteral("parent_id"), parentId },
        { QStringLiteral("island"), island },
        { QStringLiteral("epoch"), epoch },
        { QStringLiteral("wave"), wave },
        { QStringLiteral("rev"), rev },
        { QStringLiteral("profile"), profile },
        { QStringLiteral("effort"), effort },
        { QStringLiteral("paper_tactic"), paperTactic },
        { QStringLiteral("complexity_bucket"), complexityBucket },
        { QStringLiteral("verified"), verified },
        { QStringLiteral("counterproof_passed"), counterproofPassed },
        { QStringLiteral("counterproof_reason"), counterproofReason },
        { QStringLiteral("summary"), summary },
        { QStringLiteral("diff_stat"), diffStat },
        { QStringLiteral("tokens"), double(tokens) },
        { QStringLiteral("wall_ms"), double(wallMs) },
        { QStringLiteral("recorded_at_ms"), double(recordedAtMs) },
    };
    if (metric)
        o.insert(QStringLiteral("metric"), *metric);
    return o;
}

CandidateEntry CandidateEntry::fromJson(const QJsonObject &o)
{
    CandidateEntry e;
    e.candidateId = o.value(QStringLiteral("candidate_id")).toString();
    e.parentId = o.value(QStringLiteral("parent_id")).toString();
    e.island = o.value(QStringLiteral("island")).toInt();
    e.epoch = o.value(QStringLiteral("epoch")).toInt();
    e.wave = o.value(QStringLiteral("wave")).toInt();
    e.rev = o.value(QStringLiteral("rev")).toString();
    e.profile = o.value(QStringLiteral("profile")).toString();
    e.effort = o.value(QStringLiteral("effort")).toString();
    e.paperTactic = o.value(QStringLiteral("paper_tactic")).toString();
    e.complexityBucket = o.value(QStringLiteral("complexity_bucket")).toString();
    if (o.contains(QStringLiteral("metric")) && o.value(QStringLiteral("metric")).isDouble())
        e.metric = o.value(QStringLiteral("metric")).toDouble();
    e.verified = o.value(QStringLiteral("verified")).toBool();
    e.counterproofPassed = o.value(QStringLiteral("counterproof_passed")).toBool();
    e.counterproofReason = o.value(QStringLiteral("counterproof_reason")).toString();
    e.summary = o.value(QStringLiteral("summary")).toString();
    e.diffStat = o.value(QStringLiteral("diff_stat")).toString();
    e.tokens = qint64(o.value(QStringLiteral("tokens")).toDouble());
    e.wallMs = qint64(o.value(QStringLiteral("wall_ms")).toDouble());
    e.recordedAtMs = qint64(o.value(QStringLiteral("recorded_at_ms")).toDouble());
    return e;
}

QJsonObject IslandStats::toJson() const
{
    QJsonObject o{
        { QStringLiteral("island"), island },
        { QStringLiteral("candidates"), candidates },
        { QStringLiteral("elites"), elites },
        { QStringLiteral("resets"), resets },
        { QStringLiteral("best_rev"), bestRev },
        { QStringLiteral("best_candidate_id"), bestCandidateId },
        { QStringLiteral("epochs_without_improvement"), epochsWithoutImprovement },
    };
    if (bestMetric)
        o.insert(QStringLiteral("best_metric"), *bestMetric);
    return o;
}

IslandStats IslandStats::fromJson(const QJsonObject &o)
{
    IslandStats s;
    s.island = o.value(QStringLiteral("island")).toInt();
    s.candidates = o.value(QStringLiteral("candidates")).toInt();
    s.elites = o.value(QStringLiteral("elites")).toInt();
    s.resets = o.value(QStringLiteral("resets")).toInt();
    if (o.contains(QStringLiteral("best_metric")) && o.value(QStringLiteral("best_metric")).isDouble())
        s.bestMetric = o.value(QStringLiteral("best_metric")).toDouble();
    s.bestRev = o.value(QStringLiteral("best_rev")).toString();
    s.bestCandidateId = o.value(QStringLiteral("best_candidate_id")).toString();
    s.epochsWithoutImprovement = o.value(QStringLiteral("epochs_without_improvement")).toInt();
    return s;
}

QJsonObject FailureLesson::toJson() const
{
    return QJsonObject{
        { QStringLiteral("island"), island },
        { QStringLiteral("epoch"), epoch },
        { QStringLiteral("candidate_id"), candidateId },
        { QStringLiteral("paper_tactic"), paperTactic },
        { QStringLiteral("stage"), stage },
        { QStringLiteral("reason"), reason },
        { QStringLiteral("recorded_at_ms"), double(recordedAtMs) },
    };
}

FailureLesson FailureLesson::fromJson(const QJsonObject &o)
{
    FailureLesson f;
    f.island = o.value(QStringLiteral("island")).toInt();
    f.epoch = o.value(QStringLiteral("epoch")).toInt();
    f.candidateId = o.value(QStringLiteral("candidate_id")).toString();
    f.paperTactic = o.value(QStringLiteral("paper_tactic")).toString();
    f.stage = o.value(QStringLiteral("stage")).toString();
    f.reason = o.value(QStringLiteral("reason")).toString();
    f.recordedAtMs = qint64(o.value(QStringLiteral("recorded_at_ms")).toDouble());
    return f;
}

ProgramArchive::ProgramArchive(int numIslands, goals::Direction direction)
    : m_direction(direction)
{
    const int n = std::max(1, numIslands);
    for (int i = 0; i < n; ++i) {
        IslandStats st;
        st.island = i;
        m_islands.append(st);
    }
}

bool ProgramArchive::isBetter(double candidate, double incumbent) const
{
    return m_direction == goals::Direction::Minimize ? (candidate < incumbent) : (candidate > incumbent);
}

void ProgramArchive::setBaseline(const QString &rev, double metric)
{
    m_baselineRev = rev;
    m_baselineMetric = metric;
    if (!m_globalBestMetric) {
        m_globalBestMetric = metric;
        m_globalBestRev = rev;
        m_globalBestCandidateId = QStringLiteral("baseline");
    }
    for (IslandStats &st : m_islands) {
        if (!st.bestMetric) {
            st.bestMetric = metric;
            st.bestRev = rev;
            st.bestCandidateId = QStringLiteral("baseline");
        }
    }
}

QString ProgramArchive::cellKey(const CandidateEntry &e) const
{
    const QString bucket = e.complexityBucket.isEmpty() ? QStringLiteral("medium") : e.complexityBucket;
    const QString tactic = e.paperTactic.isEmpty() ? QStringLiteral("general") : e.paperTactic;
    return QStringLiteral("%1|%2|%3").arg(e.island).arg(bucket, tactic);
}

QString ProgramArchive::complexityBucketForBytes(qint64 bytes)
{
    if (bytes <= 1024)
        return QStringLiteral("compact");
    if (bytes <= 4096)
        return QStringLiteral("medium");
    return QStringLiteral("large");
}

bool ProgramArchive::recordCandidate(const CandidateEntry &rawEntry)
{
    CandidateEntry entry = rawEntry;
    if (entry.recordedAtMs == 0)
        entry.recordedAtMs = QDateTime::currentMSecsSinceEpoch();
    if (entry.island < 0 || entry.island >= m_islands.size())
        entry.island = 0;
    if (entry.complexityBucket.isEmpty())
        entry.complexityBucket = QStringLiteral("medium");

    m_candidates.append(entry);
    IslandStats &isl = m_islands[entry.island];
    ++isl.candidates;

    // Record failure lessons for AlphaEvolve failure-aware prompting.
    if (!entry.verified) {
        FailureLesson fl;
        fl.island = entry.island;
        fl.epoch = entry.epoch;
        fl.candidateId = entry.candidateId;
        fl.paperTactic = entry.paperTactic;
        fl.stage = entry.metric ? QStringLiteral("verify") : QStringLiteral("metric");
        fl.reason = entry.counterproofReason.isEmpty() ? entry.summary.left(300) : entry.counterproofReason.left(300);
        fl.recordedAtMs = entry.recordedAtMs;
        if (!fl.reason.isEmpty())
            m_failures.append(fl);
        return false;
    }
    if (!entry.counterproofPassed) {
        FailureLesson fl;
        fl.island = entry.island;
        fl.epoch = entry.epoch;
        fl.candidateId = entry.candidateId;
        fl.paperTactic = entry.paperTactic;
        fl.stage = QStringLiteral("counterproof");
        fl.reason = entry.counterproofReason.left(400);
        fl.recordedAtMs = entry.recordedAtMs;
        m_failures.append(fl);
        return false;
    }
    if (!entry.metric)
        return false;

    // Update MAP-Elites cell for this (island, complexityBucket, tacticFamily).
    const QString ck = cellKey(entry);
    const auto it = m_cells.constFind(ck);
    if (it == m_cells.cend() || !it->metric || isBetter(*entry.metric, *it->metric)) {
        const bool isNewCell = (it == m_cells.cend());
        m_cells.insert(ck, entry);
        if (isNewCell)
            ++isl.elites;
    }

    // Update island best.
    if (!isl.bestMetric || isBetter(*entry.metric, *isl.bestMetric)) {
        isl.bestMetric = *entry.metric;
        isl.bestRev = entry.rev;
        isl.bestCandidateId = entry.candidateId;
    }

    // Update global proven best (only verified + counterproofPassed reach here).
    if (!m_globalBestMetric || isBetter(*entry.metric, *m_globalBestMetric)) {
        m_globalBestMetric = *entry.metric;
        m_globalBestRev = entry.rev;
        m_globalBestCandidateId = entry.candidateId;
        return true;
    }
    return false;
}

void ProgramArchive::recordFailure(const FailureLesson &lesson)
{
    FailureLesson fl = lesson;
    if (fl.reason.trimmed().isEmpty())
        return;
    fl.reason = fl.reason.left(400);
    if (fl.recordedAtMs <= 0)
        fl.recordedAtMs = QDateTime::currentMSecsSinceEpoch();
    m_failures.append(fl);
    constexpr int kMaxFailures = 40;
    if (m_failures.size() > kMaxFailures)
        m_failures.remove(0, m_failures.size() - kMaxFailures);
}

void ProgramArchive::markEpochComplete(int activeIsland, bool improvedIsland)
{
    if (activeIsland < 0 || activeIsland >= m_islands.size())
        return;
    IslandStats &isl = m_islands[activeIsland];
    if (improvedIsland)
        isl.epochsWithoutImprovement = 0;
    else
        ++isl.epochsWithoutImprovement;
}

int ProgramArchive::maybeResetWeakestIsland(int epoch, int resetEveryEpochs, const QString &nextTactic)
{
    if (m_islands.size() < 2 || resetEveryEpochs <= 0 || epoch <= 0 || (epoch % resetEveryEpochs) != 0)
        return -1;
    if (!m_globalBestMetric || m_globalBestRev.isEmpty())
        return -1;

    int weakest = -1;
    for (int i = 0; i < m_islands.size(); ++i) {
        const IslandStats &st = m_islands.at(i);
        // Never reset the island holding the global best elite unless all share the baseline.
        if (st.bestCandidateId == m_globalBestCandidateId && m_globalBestCandidateId != QLatin1String("baseline"))
            continue;
        if (weakest < 0) {
            weakest = i;
            continue;
        }
        const IslandStats &wk = m_islands.at(weakest);
        const bool stWorse = (st.bestMetric && wk.bestMetric && isBetter(*wk.bestMetric, *st.bestMetric));
        const bool stMoreStale = (st.epochsWithoutImprovement > wk.epochsWithoutImprovement);
        if (stWorse || (st.bestMetric == wk.bestMetric && stMoreStale))
            weakest = i;
    }
    if (weakest < 0)
        return -1;

    // Remove old MAP-Elites cells belonging to the reset island and re-seed from global best.
    const QString prefix = QString::number(weakest) + QLatin1Char('|');
    for (const QString &k : m_cells.keys()) {
        if (k.startsWith(prefix))
            m_cells.remove(k);
    }
    IslandStats &isl = m_islands[weakest];
    isl.bestMetric = m_globalBestMetric;
    isl.bestRev = m_globalBestRev;
    isl.bestCandidateId = m_globalBestCandidateId;
    isl.elites = 0;
    isl.epochsWithoutImprovement = 0;
    ++isl.resets;

    if (!nextTactic.isEmpty()) {
        FailureLesson note;
        note.island = weakest;
        note.epoch = epoch;
        note.candidateId = QStringLiteral("reset");
        note.paperTactic = nextTactic;
        note.stage = QStringLiteral("reset");
        note.reason = QStringLiteral("Ilha %1 reiniciada a partir da melhor elite global (%2) para explorar '%3'.")
                          .arg(weakest)
                          .arg(*m_globalBestMetric, 0, 'g', 10)
                          .arg(nextTactic);
        note.recordedAtMs = QDateTime::currentMSecsSinceEpoch();
        m_failures.append(note);
    }
    return weakest;
}

InspirationPack ProgramArchive::sampleInspirations(int islandId, int maxElites, int maxFailures, quint64 seed) const
{
    InspirationPack pack;
    pack.island = islandId;

    QList<CandidateEntry> ownElites;
    QList<CandidateEntry> otherElites;
    for (auto it = m_cells.cbegin(); it != m_cells.cend(); ++it) {
        if (!it->metric || !it->verified || !it->counterproofPassed)
            continue;
        if (it->island == islandId)
            ownElites.append(*it);
        else
            otherElites.append(*it);
    }

    auto sortBestFirst = [this](QList<CandidateEntry> &list) {
        std::sort(list.begin(), list.end(), [this](const CandidateEntry &a, const CandidateEntry &b) {
            return isBetter(*a.metric, *b.metric);
        });
    };
    sortBestFirst(ownElites);
    sortBestFirst(otherElites);

    // FunSearch temperature-weighted softmax sampling over island elites (without replacement).
    if (!ownElites.isEmpty() && maxElites > 0) {
        const int want = std::min<int>(maxElites, int(ownElites.size()));
        QList<CandidateEntry> pool = ownElites;
        std::mt19937_64 rng(seed ^ (quint64(islandId + 1) * 0x9e3779b97f4a7c15ULL));
        for (int pick = 0; pick < want && !pool.isEmpty(); ++pick) {
            std::vector<double> weights;
            weights.reserve(size_t(pool.size()));
            double maxScore = -1e300;
            for (const CandidateEntry &c : std::as_const(pool)) {
                const double s = (m_direction == goals::Direction::Minimize) ? -(*c.metric) : (*c.metric);
                if (s > maxScore)
                    maxScore = s;
            }
            const double scale = std::max(1.0, std::abs(maxScore) * 0.25);
            for (const CandidateEntry &c : std::as_const(pool)) {
                const double s = (m_direction == goals::Direction::Minimize) ? -(*c.metric) : (*c.metric);
                weights.push_back(std::exp(std::max(-20.0, (s - maxScore) / scale)));
            }
            std::discrete_distribution<int> dist(weights.begin(), weights.end());
            const int idx = dist(rng);
            pack.elites.append(pool.takeAt(idx));
        }
    }

    // AlphaGeometry 2 SKEST: share top proven insights from OTHER islands.
    const int skestLimit = std::min<int>(2, int(otherElites.size()));
    for (int i = 0; i < skestLimit; ++i)
        pack.skestShared.append(otherElites.at(i));

    // AlphaEvolve failure-aware prompting: surface latest verify/counterproof failures.
    if (maxFailures > 0) {
        for (int i = int(m_failures.size()) - 1; i >= 0 && pack.failures.size() < maxFailures; --i) {
            if (m_failures.at(i).stage != QLatin1String("reset"))
                pack.failures.append(m_failures.at(i));
        }
    }
    return pack;
}

QString ProgramArchive::baseRevForIsland(int islandId) const
{
    if (islandId >= 0 && islandId < m_islands.size()) {
        const IslandStats &st = m_islands.at(islandId);
        if (!st.bestRev.isEmpty())
            return st.bestRev;
    }
    if (!m_globalBestRev.isEmpty())
        return m_globalBestRev;
    return m_baselineRev;
}

IslandStats ProgramArchive::islandStats(int islandId) const
{
    if (islandId >= 0 && islandId < m_islands.size())
        return m_islands.at(islandId);
    return IslandStats{};
}

QJsonObject ProgramArchive::toJson() const
{
    QJsonArray islArr;
    for (const IslandStats &st : m_islands)
        islArr.append(st.toJson());
    QJsonArray candArr;
    for (const CandidateEntry &c : m_candidates)
        candArr.append(c.toJson());
    QJsonArray cellArr;
    for (auto it = m_cells.cbegin(); it != m_cells.cend(); ++it) {
        QJsonObject co = it.value().toJson();
        co.insert(QStringLiteral("cell_key"), it.key());
        cellArr.append(co);
    }
    QJsonArray failArr;
    for (const FailureLesson &f : m_failures)
        failArr.append(f.toJson());

    QJsonObject o{
        { QStringLiteral("version"), 1 },
        { QStringLiteral("direction"), m_direction == goals::Direction::Maximize ? QStringLiteral("maximize") : QStringLiteral("minimize") },
        { QStringLiteral("baseline_rev"), m_baselineRev },
        { QStringLiteral("global_best_rev"), m_globalBestRev },
        { QStringLiteral("global_best_candidate_id"), m_globalBestCandidateId },
        { QStringLiteral("cell_count"), int(m_cells.size()) },
        { QStringLiteral("islands"), islArr },
        { QStringLiteral("candidates"), candArr },
        { QStringLiteral("cells"), cellArr },
        { QStringLiteral("failures"), failArr },
    };
    if (m_baselineMetric)
        o.insert(QStringLiteral("baseline_metric"), *m_baselineMetric);
    if (m_globalBestMetric)
        o.insert(QStringLiteral("global_best_metric"), *m_globalBestMetric);
    return o;
}

bool ProgramArchive::save(const QString &path, QString *error) const
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("Nao foi possivel salvar archive em %1.").arg(path);
        return false;
    }
    f.write(QJsonDocument(toJson()).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        if (error)
            *error = QStringLiteral("Falha ao confirmar archive em %1.").arg(path);
        return false;
    }
    return true;
}

std::optional<ProgramArchive> ProgramArchive::load(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Archive nao encontrado: %1").arg(path);
        return std::nullopt;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("Archive JSON invalido em %1: %2").arg(path, pe.errorString());
        return std::nullopt;
    }
    const QJsonObject o = doc.object();
    const QString dirStr = o.value(QStringLiteral("direction")).toString();
    const auto dir = (dirStr == QLatin1String("maximize")) ? goals::Direction::Maximize : goals::Direction::Minimize;
    const QJsonArray islArr = o.value(QStringLiteral("islands")).toArray();
    ProgramArchive ar(std::max<int>(1, int(islArr.size())), dir);
    ar.m_islands.clear();
    for (const QJsonValue &v : islArr)
        ar.m_islands.append(IslandStats::fromJson(v.toObject()));
    if (ar.m_islands.isEmpty()) {
        IslandStats st;
        st.island = 0;
        ar.m_islands.append(st);
    }
    ar.m_baselineRev = o.value(QStringLiteral("baseline_rev")).toString();
    if (o.contains(QStringLiteral("baseline_metric")) && o.value(QStringLiteral("baseline_metric")).isDouble())
        ar.m_baselineMetric = o.value(QStringLiteral("baseline_metric")).toDouble();
    ar.m_globalBestRev = o.value(QStringLiteral("global_best_rev")).toString();
    ar.m_globalBestCandidateId = o.value(QStringLiteral("global_best_candidate_id")).toString();
    if (o.contains(QStringLiteral("global_best_metric")) && o.value(QStringLiteral("global_best_metric")).isDouble())
        ar.m_globalBestMetric = o.value(QStringLiteral("global_best_metric")).toDouble();
    for (const QJsonValue &v : o.value(QStringLiteral("candidates")).toArray())
        ar.m_candidates.append(CandidateEntry::fromJson(v.toObject()));
    for (const QJsonValue &v : o.value(QStringLiteral("cells")).toArray()) {
        const QJsonObject co = v.toObject();
        ar.m_cells.insert(co.value(QStringLiteral("cell_key")).toString(), CandidateEntry::fromJson(co));
    }
    for (const QJsonValue &v : o.value(QStringLiteral("failures")).toArray())
        ar.m_failures.append(FailureLesson::fromJson(v.toObject()));
    return ar;
}

} // namespace zabot::research
