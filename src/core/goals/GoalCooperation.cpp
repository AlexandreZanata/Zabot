#include "GoalEngine.h"

#include "AdaptiveSwarm.h"
#include "RunSupport.h"

#include <QDateTime>

namespace zabot::goals {

void GoalEngine::planTeam(Lane &lane)
{
    const int desired = swarm::chooseSize(m_state.cooperation, int(m_spec.nodes.size()) - 1);
    lane.teamSize = desired;
    lane.integrationSkipped = false;
    lane.nextHypothesis.clear();
    lane.contributions = {};
    while (lane.teamSize > 1) {
        bool ready = true;
        for (int i : std::as_const(m_spec.topoOrder)) {
            const auto &node = m_spec.nodes[i];
            if (node.access == NodeAccess::Read && swarm::selected(m_spec, lane.teamSize, i)
                && pickProfile(node.role, lane.index, {}).isEmpty()) {
                ready = false;
                break;
            }
        }
        if (ready)
            break;
        lane.teamSize = lane.teamSize == 10 ? 5 : lane.teamSize == 5 ? 3 : 1;
    }
    QJsonArray selected;
    for (int i : std::as_const(m_spec.topoOrder)) {
        if (swarm::selected(m_spec, lane.teamSize, i))
            selected.append(m_spec.nodes[i].id);
        else
            lane.nodes[i].st = NodeRun::St::Done;
    }
    event(QStringLiteral("goals.team_selected"),
          {{"iteration", lane.iteration}, {"lane", lane.index + 1}, {"desired", desired},
           {"size", lane.teamSize}, {"nodes", selected}});
    say(QStringLiteral("  Equipe adaptativa com %1 agente(s).").arg(lane.teamSize));
}

bool GoalEngine::canSkipIntegration(const Lane &lane) const
{
    int approvals = 0;
    for (int i : m_spec.reviewers) {
        if (!swarm::selected(m_spec, lane.teamSize, i))
            continue;
        if (!swarm::approved(lane.nodes[i].output))
            return false;
        ++approvals;
    }
    return approvals > 0;
}

void GoalEngine::rememberTeam(const Lane &lane, bool kept)
{
    QJsonObject contributions = lane.contributions;
    QJsonArray suggestions;
    bool reviewUsed = false;
    bool analysisUsed = false;
    for (int i : m_spec.topoOrder) {
        const NodeRun &nr = lane.nodes[i];
        const NodeSpec &node = m_spec.nodes[i];
        if (nr.profile.isEmpty() || node.access != NodeAccess::Read || nr.st != NodeRun::St::Done)
            continue;
        const bool review = m_spec.reviewers.contains(i);
        const auto &receiver = lane.nodes[review ? m_spec.integration : m_spec.author];
        const bool used = swarm::used(receiver.output).contains(node.id);
        analysisUsed |= used && !review;
        reviewUsed |= used && review;
        auto entry = contributions.value(nr.profile).toObject();
        entry.insert("used", entry.value("used").toInt() + int(used));
        contributions.insert(nr.profile, entry);
        suggestions.append(QJsonObject{{"node", node.id}, {"used", used},
                                      {"note", runs::redact(nr.output).simplified().right(160)}});
    }
    QJsonObject row{{"iteration", lane.iteration}, {"lane", lane.index + 1}, {"size", lane.teamSize},
                    {"kept", kept}, {"analysis_used", analysisUsed}, {"review_used", reviewUsed},
                    {"integration_skipped", lane.integrationSkipped}, {"suggestions", suggestions},
                    {"contributions", contributions}, {"summary", runs::redact(lane.summary).left(280)},
                    {"failure", lane.failKind}, {"verified", lane.verified}};
    if (lane.metric)
        row.insert("measured", *lane.metric);
    if (m_state.bestMetric)
        row.insert("best", *m_state.bestMetric);
    if (kept && !lane.nextHypothesis.isEmpty())
        row.insert("next", lane.nextHypothesis);
    m_state.cooperation.append(row);
    while (m_state.cooperation.size() > 12)
        m_state.cooperation.removeFirst();
    event(QStringLiteral("goals.team_evaluated"), row);
}

void GoalEngine::verifyWithAnalysis(int k, std::function<void(bool, QString)> done)
{
    const Lane &l = m_lanes[k];
    const auto alive = laneAlive(k);
    const bool another = (!m_spec.maxIterations || l.iteration < m_spec.maxIterations)
        && (!m_state.deadlineMs || m_state.deadlineMs - QDateTime::currentMSecsSinceEpoch() > 60000)
        && !(m_spec.stopOnGoal && hitsTarget(*l.metric));
    if (!m_spec.adaptive || l.teamSize <= 1 || l.repairs || !another) {
        verifyCandidate(k, alive, done);
        return;
    }

    // Use a selected analyst's existing read-only slot. Join the two callbacks before
    // any repair, reset or new writer can touch this worktree. Only verification gates promotion.
    const int analyst = m_spec.analysts.first();
    const NodeRun &reader = l.nodes[analyst];
    if (reader.profile.isEmpty() || !profileAvailable(reader.profile)) {
        verifyCandidate(k, alive, done);
        return;
    }
    struct Pending {
        bool analyzed = false;
        std::optional<bool> verified;
        QString error;
        QString idea;
    };
    auto pending = std::make_shared<Pending>();
    auto join = [this, k, pending, done, alive]() {
        if (!alive() || !pending->analyzed || !pending->verified.has_value())
            return;
        if (*pending->verified)
            m_lanes[k].nextHypothesis = pending->idea;
        done(*pending->verified, pending->error);
    };
    AgentSlot *slot = obtainSlot(reader.slotKey, reader.profile, l.dir, true);
    const QString prompt = goalBlock() + instructionsBlock(slot, reader.slotKey) + rulesBlock(k, m_spec.nodes[analyst])
        + QStringLiteral("\n## Próxima hipótese\nA verificação está em curso. Em até três linhas, proponha outra "
                         "melhoria para o próximo ciclo, com função e teste. Não altere arquivos.\n");
    const auto profile = reader.profile;
    const int budget = m_spec.nodes[analyst].timeoutS > 0 ? m_spec.nodes[analyst].timeoutS : m_spec.turnTimeoutS;
    slot->runTurn(prompt, qMin(45, budget) * 1000, [this, k, profile, pending, alive, join](const TurnResult &r) {
        if (!alive())
            return;
        recordTurn(profile, r, QStringLiteral("próxima hipótese"),
                   {{"iteration", m_lanes[k].iteration}, {"lane", k + 1}, {"speculative", true}});
        if (r.ok())
            pending->idea = runs::redact(r.text).simplified().right(320);
        pending->analyzed = true;
        join();
    });
    verifyCandidate(k, alive, [pending, join](bool ok, const QString &error) {
        pending->verified = ok;
        pending->error = error;
        join();
    });
}

} // namespace zabot::goals
