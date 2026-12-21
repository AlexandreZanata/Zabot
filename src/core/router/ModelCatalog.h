#pragma once

#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace zabot::router {

struct CatalogSource {
    QString id;
    QString name;
    QString kind;        // bundled_prior | artificial_analysis_api | external_snapshot | vendor_report | local_override
    double trustWeight = -1.0; // < 0 means default for kind (ADR-0019)
    QString url;
    QString fetchedAt;
    QString attribution;
    QJsonObject toJson() const;
    static CatalogSource fromJson(const QJsonObject &o);
};

struct BenchmarkScale {
    double floor = 0.0;
    double frontier = 1.0;
};

struct BillingInfo {
    QString mode = QStringLiteral("payg"); // free | subscription | payg
    double inputPer1mUsd = 0.0;
    double outputPer1mUsd = 0.0;
    double cachePer1mUsd = 0.0;
    double monthlyCostUsd = 0.0;
    double estTurnsPerWindow = 100.0;
    double relativeWeight = -1.0; // >= 0 overrides calculated subscription weight
    QJsonObject toJson() const;
    static BillingInfo fromJson(const QJsonObject &o);
};

struct SpeedInfo {
    double outputTps = 60.0;
    double ttftMs = 1000.0;
    double verbosityFactor = 1.0;
    QJsonObject toJson() const;
    static SpeedInfo fromJson(const QJsonObject &o);
};

struct EffortOverride {
    QHash<QString, double> benchmarks; // Optional exact benchmark scores measured at this effort.
    double outputTps = 0.0;
    double ttftMs = 0.0;
    double qualityFactor = -1.0;       // < 0 means derive from curve
    double costMultiplier = -1.0;      // < 0 means derive from curve
    double timeMultiplier = -1.0;      // < 0 means derive from curve
    QJsonObject toJson() const;
    static EffortOverride fromJson(const QJsonObject &o);
};

struct ModelEntry {
    QString id;
    QString provider;
    QString displayName;
    QStringList aliases;
    QStringList sourceIds;
    QHash<QString, double> benchmarks; // 0.0 - 1.0
    SpeedInfo speed;
    QString defaultEffort;
    QStringList supportedEfforts;
    QHash<QString, EffortOverride> effortOverrides;
    BillingInfo billing;
    QString notes;
    QJsonObject toJson() const;
    static ModelEntry fromJson(const QJsonObject &o);
};

// Modular, versioned benchmark/speed/pricing catalog (ADR-0017, INV-01).
// Pure QtCore with zero network or LLM calls.
class ModelCatalog
{
public:
    ModelCatalog() = default;

    bool loadFromFile(const QString &path, QString *error = nullptr);
    bool loadFromJson(const QJsonObject &root, QString *error = nullptr);
    bool saveToFile(const QString &path, QString *error = nullptr) const;
    QJsonObject toJson() const;

    void mergeCatalog(const ModelCatalog &other);
    void upsertSource(const CatalogSource &src);
    void upsertModel(const ModelEntry &entry);

    // Parses Artificial Analysis Data API v2 JSON (`{"data": [...]}` or `[...]`)
    // and merges headline intelligence/coding/speed/pricing while preserving attribution.
    int mergeArtificialAnalysisV2(const QJsonDocument &doc, const QString &sourceUrl,
                                  const QString &fetchedDate = QString(), QString *error = nullptr);

    // Parses modular external benchmark JSON snapshots (SWE-bench, LiveCodeBench, Terminal-Bench,
    // Aider Polyglot, BFCL, etc.). Accepts either {"models": {"id": {...}}} or {"models": [{"id":..,"benchmarks":{..}}]}.
    int mergeExternalBenchmarks(const QJsonObject &doc, const QString &defaultSourceId,
                                const QString &defaultSourceName, const QString &defaultAttribution,
                                QString *error = nullptr);

    const ModelEntry *findById(const QString &id) const;
    const ModelEntry *resolve(const QString &agent, const QString &model) const;
    QList<ModelEntry> models() const { return m_models; }
    QList<CatalogSource> sources() const { return m_sources; }
    QHash<QString, BenchmarkScale> benchmarkScales() const { return m_benchmarkScales; }
    void setBenchmarkScale(const QString &metric, double floor, double frontier);
    double sourceTrustFor(const ModelEntry *model) const;
    static double defaultTrustForKind(const QString &kind);
    QStringList attributionsFor(const QStringList &sourceIds) const;
    QStringList allAttributions() const;
    QString updated() const { return m_updated; }

    // Default repo catalog lookup helper (checks $ZABOT_DATA_DIR/benchmarks/model-catalog.json first).
    static QString defaultUserCatalogPath();
    static QString bundledCatalogPath();

private:
    QString m_updated;
    QHash<QString, BenchmarkScale> m_benchmarkScales;
    QList<CatalogSource> m_sources;
    QList<ModelEntry> m_models;
};

} // namespace zabot::router
