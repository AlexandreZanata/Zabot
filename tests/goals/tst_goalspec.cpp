// Unit tests for the continuous-goal spec and the JSON extractor (ADR-0010).

#include "core/goals/GoalEngine.h"
#include "core/goals/AdaptiveSwarm.h"
#include "core/goals/GoalSpec.h"
#include "core/goals/RunSupport.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

using namespace zabot::goals;

class TstGoalSpec : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    QJsonObject validSpec() const
    {
        return QJsonDocument::fromJson(R"JSON({
          "version": 1,
          "name": "teste",
          "instructions": "instrucoes.md",
          "goal": {"description": "reduzir", "metric": {"command": "cat v", "pattern": "v=(\\d+)", "direction": "minimize", "target": 3}},
          "agents": {"a": {"agent": "codex", "command": "fake"}, "b": {"agent": "gemini", "command": "fake"}},
          "roles": {"pesquisador": {"agents": ["a", "b"]}},
          "graph": {
            "lanes": 2,
            "nodes": [
              {"id": "ler", "role": "pesquisador", "access": "read", "task": "leia"},
              {"id": "ler2", "role": "pesquisador", "access": "read", "task": "leia também"},
              {"id": "mudar", "continue": "ler", "task": "mude"},
              {"id": "testar", "type": "command", "command": "true"}
            ],
            "edges": [["ler", "mudar"], ["ler2", "mudar"], ["mudar", "testar"]]
          }
        })JSON").object();
    }

    std::optional<GoalSpec> load(const QJsonObject &o, QStringList *errors)
    {
        const QString path = m_dir.filePath(QStringLiteral("goal.json"));
        QFile f(path);
        f.open(QIODevice::WriteOnly | QIODevice::Truncate);
        f.write(QJsonDocument(o).toJson());
        f.close();
        return loadGoalSpec(path, errors);
    }

private slots:
    void adaptiveSelection()
    {
        QJsonArray memory;
        QCOMPARE(swarm::chooseSize(memory, 10), 3);
        for (int size : {1, 3, 5, 10}) {
            memory.append(QJsonObject{{"size", size}, {"kept", false}});
            QCOMPARE(swarm::chooseSize(memory, 10), size == 1 ? 3 : size == 3 ? 5 : 10);
            QVERIFY(swarm::chooseSize(memory, 3) <= 3);
        }
        memory.append(QJsonObject{{"size", 10}, {"kept", true}, {"analysis_used", true}});
        QCOMPARE(swarm::chooseSize(memory, 10), 5);
        memory.append(QJsonObject{{"size", 5}, {"kept", true}});
        QCOMPARE(swarm::chooseSize(memory, 10), 1);
        QVERIFY(swarm::approved(R"({"verdict":"approve","issues":[]})"));
        QVERIFY(!swarm::approved(R"({"verdict":"approve","issues":["fix"]})"));
        QVERIFY(!swarm::approved(R"({"verdict":"approve"})"));
        QVERIFY(!swarm::approved(R"(no {"verdict":"approve","issues":[]})"));
    }

    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        QFile f(m_dir.filePath(QStringLiteral("instrucoes.md")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("# instruções\n");
    }

    void durableRunFiles()
    {
        namespace runs = zabot::runs;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("state.json");
        QJsonObject env{{"TEST_API_KEY", "sentinel"}, {"mode", "normal"}};
        QJsonObject state{{"profiles", QJsonArray{env}}, {"text", "Bearer sentinel"}, {"total_tokens", 3}};
        QVERIFY(runs::writeJson(path, state));
        const auto saved = runs::readJson(path);
        QVERIFY(!QJsonDocument(saved).toJson().contains("sentinel"));
        QCOMPARE(saved["total_tokens"].toInt(), 3);
        QCOMPARE(saved["profiles"].toArray().first().toObject()["mode"].toString(), QStringLiteral("normal"));
        const QString log = dir.filePath("test.log");
        runs::appendLog(log, QByteArray(1024 * 1024, 'x'));
        runs::appendLog(log, "password=sentinel\n");
        QCOMPARE(QFileInfo(log + ".1").size(), 1024 * 1024);
        QFile f(log);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("password=[redacted]\n"));

        const QString journal = dir.filePath("journal.jsonl");
        QVERIFY(runs::append(journal, "{\"seq\":1}\n"));
        const auto cp = runs::offsets(dir.path(), "/journal.jsonl", 2);
        QVERIFY(runs::append(journal, "{\"seq\":2"));
        qint64 seq = 0;
        QVERIFY(runs::recover(dir.path(), "/journal.jsonl", cp, &seq));
        QCOMPARE(seq, 2);
        QCOMPARE(QFileInfo(journal).size(), cp.value("journal_bytes").toInteger());
        QVERIFY(QFile::resize(journal, 2));
        QVERIFY(!runs::recover(dir.path(), "/journal.jsonl", cp, &seq));
        QCOMPARE(QFileInfo(journal).size(), 2);
    }

    void acceptsValidSpec()
    {
        QStringList errors;
        const auto spec = load(validSpec(), &errors);
        QVERIFY2(spec.has_value(), qPrintable(errors.join('\n')));
        QCOMPARE(spec->lanes, 2);
        QCOMPARE(spec->nodes.size(), 4);
        QCOMPARE(spec->nodes[spec->nodeIndex("mudar")].role, QStringLiteral("pesquisador"));  // inherited via continue
        QVERIFY(spec->isAncestor(spec->nodeIndex("ler"), spec->nodeIndex("testar")));
        QVERIFY(spec->protectedPaths.contains(QStringLiteral(".zabot/")));
        QCOMPARE(spec->topoOrder.last(), spec->nodeIndex("testar"));
    }

    void rejectsCycle()
    {
        QJsonObject o = validSpec();
        QJsonObject g = o.value("graph").toObject();
        QJsonArray edges = g.value("edges").toArray();
        edges.append(QJsonArray{ "testar", "ler" });
        g.insert("edges", edges);
        o.insert("graph", g);
        QStringList errors;
        QVERIFY(!load(o, &errors).has_value());
        QVERIFY2(errors.join('\n').contains(QStringLiteral("ciclo")), qPrintable(errors.join('\n')));
    }

    void rejectsConcurrentWriters()
    {
        QJsonObject o = validSpec();
        QJsonObject g = o.value("graph").toObject();
        QJsonArray nodes = g.value("nodes").toArray();
        QJsonObject n = nodes[1].toObject();
        n.insert("access", "write");  // ler2 writes in parallel with ler
        nodes[1] = n;
        g.insert("nodes", nodes);
        o.insert("graph", g);
        QStringList errors;
        QVERIFY(!load(o, &errors).has_value());
        QVERIFY2(errors.join('\n').contains(QStringLiteral("pode rodar junto")), qPrintable(errors.join('\n')));
    }

    void rejectsUnknownRoleAndProfile()
    {
        QJsonObject o = validSpec();
        QJsonObject roles = o.value("roles").toObject();
        roles.insert("juiz", QJsonObject{ { "agents", QJsonArray{ "inexistente" } } });
        o.insert("roles", roles);
        QJsonObject goal = o.value("goal").toObject();
        QJsonObject metric = goal.value("metric").toObject();
        metric.insert("judge", "outro");
        goal.insert("metric", metric);
        o.insert("goal", goal);
        QStringList errors;
        QVERIFY(!load(o, &errors).has_value());
        const QString all = errors.join('\n');
        QVERIFY2(all.contains(QStringLiteral("inexistente")), qPrintable(all));
        QVERIFY2(all.contains(QStringLiteral("exatamente um")), qPrintable(all));
    }

    void rejectsContinueFromNonAncestor()
    {
        QJsonObject o = validSpec();
        QJsonObject g = o.value("graph").toObject();
        QJsonArray nodes = g.value("nodes").toArray();
        QJsonObject n = nodes[2].toObject();
        n.insert("continue", "testar");
        nodes[2] = n;
        g.insert("nodes", nodes);
        o.insert("graph", g);
        QStringList errors;
        QVERIFY(!load(o, &errors).has_value());
    }

    void rejectsUnknownFieldsAndBadProtectedPath()
    {
        QJsonObject o = validSpec();
        o.insert("extra", 1);
        o.insert("workspace", QJsonObject{ { "protected", QJsonArray{ "../fora" } } });
        QStringList errors;
        QVERIFY(!load(o, &errors).has_value());
        const QString all = errors.join('\n');
        QVERIFY2(all.contains(QStringLiteral("extra")), qPrintable(all));
        QVERIFY2(all.contains(QStringLiteral("../fora")), qPrintable(all));
    }

    void defaultsAndOptions()
    {
        QStringList errors;
        auto spec = load(validSpec(), &errors);
        QVERIFY2(spec.has_value(), qPrintable(errors.join('\n')));
        QVERIFY(spec->rejectBinaryFiles);
        QVERIFY(spec->salvageOnTimeout);
        QVERIFY(spec->sandbox.toolchains);
        QVERIFY(spec->metric.baselineRequired);
        QCOMPARE(spec->metric.samples, 1);
        QVERIFY(spec->metric.aggregate == MetricSpec::Aggregate::Median);
        QCOMPARE(spec->metric.confirmSamples, 0);
        QVERIFY(!spec->metric.paired);
        QVERIFY(!spec->metricLabel().contains(QStringLiteral("pareada")));

        QJsonObject o = validSpec();
        QJsonObject goal = o.value("goal").toObject();
        QJsonObject metric = goal.value("metric").toObject();
        metric.insert("samples", 5);
        metric.insert("aggregate", "min");
        metric.insert("baseline", "optional");
        metric.insert("confirm_samples", 3);
        metric.insert("paired", true);
        goal.insert("metric", metric);
        o.insert("goal", goal);
        o.insert("workspace", QJsonObject{ { "binary_files", "allow" } });
        o.insert("resilience", QJsonObject{ { "salvage_on_timeout", false } });
        o.insert("sandbox", QJsonObject{ { "toolchains", false } });
        spec = load(o, &errors);
        QVERIFY2(spec.has_value(), qPrintable(errors.join('\n')));
        QCOMPARE(spec->metric.samples, 5);
        QVERIFY(spec->metric.aggregate == MetricSpec::Aggregate::Min);
        QCOMPARE(spec->metric.confirmSamples, 3);
        QVERIFY(spec->metric.paired);
        QVERIFY(spec->metricLabel().contains(QStringLiteral("pareada")));
        QVERIFY(!spec->metric.baselineRequired);
        QVERIFY(!spec->rejectBinaryFiles);
        QVERIFY(!spec->salvageOnTimeout);
        QVERIFY(!spec->sandbox.toolchains);
    }

    void rejectsBadOptionValues()
    {
        QJsonObject o = validSpec();
        QJsonObject goal = o.value("goal").toObject();
        QJsonObject metric = goal.value("metric").toObject();
        metric.insert("samples", 0);
        metric.insert("confirm_samples", 26);
        metric.insert("aggregate", "p90");
        metric.insert("baseline", "maybe");
        metric.insert("paired", "yes");
        goal.insert("metric", metric);
        o.insert("goal", goal);
        o.insert("workspace", QJsonObject{ { "binary_files", "sometimes" } });
        QStringList errors;
        QVERIFY(!load(o, &errors).has_value());
        const QString all = errors.join('\n');
        for (const char *key : { "samples", "confirm_samples", "aggregate", "baseline", "binary_files", "paired" })
            QVERIFY2(all.contains(QLatin1String(key)), qPrintable(all));
    }

    void pairedNeedsCommandMetric()
    {
        // A judge agent has no seeds to share: paired measurement is for command metrics only (ADR-0013).
        QJsonObject o = validSpec();
        QJsonObject goal = o.value("goal").toObject();
        goal.insert("metric", QJsonObject{ { "judge", "pesquisador" }, { "direction", "maximize" }, { "paired", true } });
        o.insert("goal", goal);
        QStringList errors;
        QVERIFY(!load(o, &errors).has_value());
        const QString all = errors.join('\n');
        QVERIFY2(all.contains(QStringLiteral("paired")) && all.contains(QStringLiteral("comando")), qPrintable(all));

        goal.insert("metric", QJsonObject{ { "judge", "pesquisador" }, { "direction", "maximize" }, { "paired", false } });
        o.insert("goal", goal);
        errors.clear();
        QVERIFY2(load(o, &errors).has_value(), qPrintable(errors.join('\n')));
    }

    void extractsJson()
    {
        auto a = GoalEngine::extractJsonObject(QStringLiteral("texto\n```json\n{\"score\": 7.5}\n```\nfim"));
        QVERIFY(a.has_value());
        QCOMPARE(a->value("score").toDouble(), 7.5);
        auto b = GoalEngine::extractJsonObject(QStringLiteral("antes {x} e depois {\"notes\": \"a {b}\", \"lane_hints\": []} fim"));
        QVERIFY(b.has_value());
        QCOMPARE(b->value("notes").toString(), QStringLiteral("a {b}"));
        QVERIFY(!GoalEngine::extractJsonObject(QStringLiteral("sem json aqui")).has_value());
    }

    void stepBudgetAndGraphPatchValidation()
    {
        QJsonObject o = validSpec();
        o.insert("resilience", QJsonObject{ { "max_tool_calls", 12 } });
        o.insert("monitor", QJsonObject{ { "role", "pesquisador" }, { "every_iterations", 2 }, { "allow_graph_patch", true } });
        QStringList errors;
        auto spec = load(o, &errors);
        QVERIFY2(spec.has_value(), qPrintable(errors.join('\n')));
        QCOMPARE(spec->maxToolCalls, 12);
        QVERIFY(spec->monitorAllowGraphPatch);

        // validateGoalGraph accepts valid edge extension and rejects cycles.
        GoalSpec bad = *spec;
        NodeSpec extra;
        extra.id = QStringLiteral("review");
        extra.type = NodeType::Agent;
        extra.role = QStringLiteral("pesquisador");
        extra.access = NodeAccess::Read;
        extra.task = QStringLiteral("review");
        bad.nodes.append(extra);
        const int idxWrite = bad.nodeIndex(QStringLiteral("testar"));
        const int idxRev = bad.nodeIndex(QStringLiteral("review"));
        bad.edges.append({ idxWrite, idxRev });
        errors.clear();
        QVERIFY2(validateGoalGraph(&bad, &errors), qPrintable(errors.join('\n')));

        bad.edges.append({ idxRev, idxWrite });
        errors.clear();
        QVERIFY(!validateGoalGraph(&bad, &errors));
    }
};

QTEST_GUILESS_MAIN(TstGoalSpec)
#include "tst_goalspec.moc"
