#include "ModelCatalog.h"

#include "../goals/RunStore.h"

#include <QCoreApplication>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QSaveFile>

#include <algorithm>

namespace zabot::router {

namespace {

double normScore(double raw)
{
    if (raw < 0.0)
        return 0.0;
    if (raw > 1.0)
        return std::clamp(raw / 100.0, 0.0, 1.0);
    return raw;
}

QString normKey(const QString &s)
{
    return s.trimmed().toLower();
}

} // namespace

QJsonObject CatalogSource::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("id"), id);
    o.insert(QStringLiteral("name"), name);
    o.insert(QStringLiteral("kind"), kind);
    if (trustWeight >= 0.0) o.insert(QStringLiteral("trust_weight"), trustWeight);
    if (!url.isEmpty()) o.insert(QStringLiteral("url"), url);
    if (!fetchedAt.isEmpty()) o.insert(QStringLiteral("fetched_at"), fetchedAt);
    o.insert(QStringLiteral("attribution"), attribution);
    return o;
}

CatalogSource CatalogSource::fromJson(const QJsonObject &o)
{
    CatalogSource s;
    s.id = o.value(QStringLiteral("id")).toString();
    s.name = o.value(QStringLiteral("name")).toString();
    s.kind = o.value(QStringLiteral("kind")).toString(QStringLiteral("external_snapshot"));
    if (o.contains(QStringLiteral("trust_weight")) && o.value(QStringLiteral("trust_weight")).isDouble())
        s.trustWeight = std::clamp(o.value(QStringLiteral("trust_weight")).toDouble(), 0.0, 1.0);
    s.url = o.value(QStringLiteral("url")).toString();
    s.fetchedAt = o.value(QStringLiteral("fetched_at")).toString();
    s.attribution = o.value(QStringLiteral("attribution")).toString();
    return s;
}

QJsonObject BillingInfo::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("mode"), mode);
    if (inputPer1mUsd > 0.0) o.insert(QStringLiteral("input_per_1m_usd"), inputPer1mUsd);
    if (outputPer1mUsd > 0.0) o.insert(QStringLiteral("output_per_1m_usd"), outputPer1mUsd);
    if (cachePer1mUsd > 0.0) o.insert(QStringLiteral("cache_per_1m_usd"), cachePer1mUsd);
    if (monthlyCostUsd > 0.0) o.insert(QStringLiteral("monthly_cost_usd"), monthlyCostUsd);
    if (estTurnsPerWindow > 0.0) o.insert(QStringLiteral("est_turns_per_window"), estTurnsPerWindow);
    if (relativeWeight >= 0.0) o.insert(QStringLiteral("relative_weight"), relativeWeight);
    return o;
}

BillingInfo BillingInfo::fromJson(const QJsonObject &o)
{
    BillingInfo b;
    b.mode = o.value(QStringLiteral("mode")).toString(QStringLiteral("payg")).toLower();
    b.inputPer1mUsd = o.value(QStringLiteral("input_per_1m_usd")).toDouble(0.0);
    b.outputPer1mUsd = o.value(QStringLiteral("output_per_1m_usd")).toDouble(0.0);
    b.cachePer1mUsd = o.value(QStringLiteral("cache_per_1m_usd")).toDouble(0.0);
    b.monthlyCostUsd = o.value(QStringLiteral("monthly_cost_usd")).toDouble(0.0);
    b.estTurnsPerWindow = qMax(1.0, o.value(QStringLiteral("est_turns_per_window")).toDouble(100.0));
    if (o.contains(QStringLiteral("relative_weight")))
        b.relativeWeight = o.value(QStringLiteral("relative_weight")).toDouble(-1.0);
    return b;
}

QJsonObject SpeedInfo::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("output_tps"), outputTps);
    o.insert(QStringLiteral("ttft_ms"), ttftMs);
    o.insert(QStringLiteral("verbosity_factor"), verbosityFactor);
    return o;
}

SpeedInfo SpeedInfo::fromJson(const QJsonObject &o)
{
    SpeedInfo s;
    s.outputTps = qMax(0.0, o.value(QStringLiteral("output_tps")).toDouble(60.0));
    s.ttftMs = qMax(0.0, o.value(QStringLiteral("ttft_ms")).toDouble(1000.0));
    s.verbosityFactor = qMax(0.1, o.value(QStringLiteral("verbosity_factor")).toDouble(1.0));
    return s;
}

QJsonObject EffortOverride::toJson() const
{
    QJsonObject o;
    if (!benchmarks.isEmpty()) {
        QJsonObject b;
        for (auto it = benchmarks.constBegin(); it != benchmarks.constEnd(); ++it)
            b.insert(it.key(), it.value());
        o.insert(QStringLiteral("benchmarks"), b);
    }
    if (outputTps > 0.0) o.insert(QStringLiteral("output_tps"), outputTps);
    if (ttftMs > 0.0) o.insert(QStringLiteral("ttft_ms"), ttftMs);
    if (qualityFactor >= 0.0) o.insert(QStringLiteral("quality_factor"), qualityFactor);
    if (costMultiplier >= 0.0) o.insert(QStringLiteral("cost_multiplier"), costMultiplier);
    if (timeMultiplier >= 0.0) o.insert(QStringLiteral("time_multiplier"), timeMultiplier);
    return o;
}

EffortOverride EffortOverride::fromJson(const QJsonObject &o)
{
    EffortOverride e;
    const QJsonObject b = o.value(QStringLiteral("benchmarks")).toObject();
    for (auto it = b.constBegin(); it != b.constEnd(); ++it) {
        if (it.value().isDouble())
            e.benchmarks.insert(it.key(), normScore(it.value().toDouble()));
    }
    e.outputTps = o.value(QStringLiteral("output_tps")).toDouble(0.0);
    e.ttftMs = o.value(QStringLiteral("ttft_ms")).toDouble(0.0);
    if (o.contains(QStringLiteral("quality_factor"))) e.qualityFactor = o.value(QStringLiteral("quality_factor")).toDouble(-1.0);
    if (o.contains(QStringLiteral("cost_multiplier"))) e.costMultiplier = o.value(QStringLiteral("cost_multiplier")).toDouble(-1.0);
    if (o.contains(QStringLiteral("time_multiplier"))) e.timeMultiplier = o.value(QStringLiteral("time_multiplier")).toDouble(-1.0);
    return e;
}

QJsonObject ModelEntry::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("id"), id);
    o.insert(QStringLiteral("provider"), provider);
    o.insert(QStringLiteral("display_name"), displayName);
    if (!aliases.isEmpty()) o.insert(QStringLiteral("aliases"), QJsonArray::fromStringList(aliases));
    if (!sourceIds.isEmpty()) o.insert(QStringLiteral("source_ids"), QJsonArray::fromStringList(sourceIds));
    QJsonObject bench;
    for (auto it = benchmarks.constBegin(); it != benchmarks.constEnd(); ++it)
        bench.insert(it.key(), it.value());
    o.insert(QStringLiteral("benchmarks"), bench);
    o.insert(QStringLiteral("speed"), speed.toJson());
    if (!defaultEffort.isEmpty()) o.insert(QStringLiteral("default_effort"), defaultEffort);
    if (!supportedEfforts.isEmpty()) o.insert(QStringLiteral("supported_efforts"), QJsonArray::fromStringList(supportedEfforts));
    if (!effortOverrides.isEmpty()) {
        QJsonObject eo;
        for (auto it = effortOverrides.constBegin(); it != effortOverrides.constEnd(); ++it)
            eo.insert(it.key(), it.value().toJson());
        o.insert(QStringLiteral("effort_overrides"), eo);
    }
    o.insert(QStringLiteral("billing"), billing.toJson());
    if (!notes.isEmpty()) o.insert(QStringLiteral("notes"), notes);
    return o;
}

ModelEntry ModelEntry::fromJson(const QJsonObject &o)
{
    ModelEntry m;
    m.id = o.value(QStringLiteral("id")).toString();
    m.provider = o.value(QStringLiteral("provider")).toString();
    m.displayName = o.value(QStringLiteral("display_name")).toString(m.id);
    for (const QJsonValue &v : o.value(QStringLiteral("aliases")).toArray())
        m.aliases << v.toString();
    for (const QJsonValue &v : o.value(QStringLiteral("source_ids")).toArray())
        m.sourceIds << v.toString();
    const QJsonObject b = o.value(QStringLiteral("benchmarks")).toObject();
    for (auto it = b.constBegin(); it != b.constEnd(); ++it) {
        if (it.value().isDouble())
            m.benchmarks.insert(it.key(), normScore(it.value().toDouble()));
    }
    m.speed = SpeedInfo::fromJson(o.value(QStringLiteral("speed")).toObject());
    m.defaultEffort = o.value(QStringLiteral("default_effort")).toString().trimmed().toLower();
    for (const QJsonValue &v : o.value(QStringLiteral("supported_efforts")).toArray()) {
        const QString ef = v.toString().trimmed().toLower();
        if (!ef.isEmpty())
            m.supportedEfforts << ef;
    }
    const QJsonObject eo = o.value(QStringLiteral("effort_overrides")).toObject();
    for (auto it = eo.constBegin(); it != eo.constEnd(); ++it) {
        if (it.value().isObject())
            m.effortOverrides.insert(it.key().trimmed().toLower(), EffortOverride::fromJson(it.value().toObject()));
    }
    m.billing = BillingInfo::fromJson(o.value(QStringLiteral("billing")).toObject());
    m.notes = o.value(QStringLiteral("notes")).toString();
    return m;
}

bool ModelCatalog::loadFromFile(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    QJsonParseError pe {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = pe.errorString();
        return false;
    }
    return loadFromJson(doc.object(), error);
}

bool ModelCatalog::loadFromJson(const QJsonObject &root, QString *error)
{
    if (root.value(QStringLiteral("schema_version")).toInt(1) != 1) {
        if (error) *error = QStringLiteral("Unsupported catalog schema_version");
        return false;
    }
    m_updated = root.value(QStringLiteral("updated")).toString(QDate::currentDate().toString(Qt::ISODate));
    m_benchmarkScales.clear();
    const QJsonObject bs = root.value(QStringLiteral("benchmark_scales")).toObject();
    for (auto it = bs.constBegin(); it != bs.constEnd(); ++it) {
        if (!it.value().isObject())
            continue;
        const QJsonObject so = it.value().toObject();
        const double fl = so.value(QStringLiteral("floor")).toDouble(0.0);
        const double fr = so.value(QStringLiteral("frontier")).toDouble(1.0);
        if (fr > fl)
            m_benchmarkScales.insert(it.key(), { fl, fr });
    }
    m_sources.clear();
    m_models.clear();
    for (const QJsonValue &v : root.value(QStringLiteral("sources")).toArray()) {
        if (v.isObject())
            upsertSource(CatalogSource::fromJson(v.toObject()));
    }
    for (const QJsonValue &v : root.value(QStringLiteral("models")).toArray()) {
        if (v.isObject())
            upsertModel(ModelEntry::fromJson(v.toObject()));
    }
    return true;
}

bool ModelCatalog::saveToFile(const QString &path, QString *error) const
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) *error = f.errorString();
        return false;
    }
    f.write(QJsonDocument(toJson()).toJson(QJsonDocument::Indented));
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

QJsonObject ModelCatalog::toJson() const
{
    QJsonObject o;
    o.insert(QStringLiteral("schema_version"), 1);
    o.insert(QStringLiteral("updated"), m_updated.isEmpty() ? QDate::currentDate().toString(Qt::ISODate) : m_updated);
    QJsonArray sa;
    for (const CatalogSource &s : m_sources)
        sa.append(s.toJson());
    o.insert(QStringLiteral("sources"), sa);
    if (!m_benchmarkScales.isEmpty()) {
        QJsonObject bs;
        for (auto it = m_benchmarkScales.constBegin(); it != m_benchmarkScales.constEnd(); ++it)
            bs.insert(it.key(), QJsonObject{ { QStringLiteral("floor"), it.value().floor },
                                             { QStringLiteral("frontier"), it.value().frontier } });
        o.insert(QStringLiteral("benchmark_scales"), bs);
    }
    QJsonArray ma;
    for (const ModelEntry &m : m_models)
        ma.append(m.toJson());
    o.insert(QStringLiteral("models"), ma);
    return o;
}

void ModelCatalog::upsertSource(const CatalogSource &src)
{
    if (src.id.isEmpty())
        return;
    for (CatalogSource &existing : m_sources) {
        if (existing.id == src.id) {
            existing = src;
            return;
        }
    }
    m_sources.append(src);
}

void ModelCatalog::upsertModel(const ModelEntry &entry)
{
    if (entry.id.isEmpty())
        return;
    for (ModelEntry &existing : m_models) {
        if (existing.id == entry.id) {
            if (!entry.provider.isEmpty()) existing.provider = entry.provider;
            if (!entry.displayName.isEmpty()) existing.displayName = entry.displayName;
            for (const QString &a : entry.aliases) {
                if (!existing.aliases.contains(a))
                    existing.aliases.append(a);
            }
            for (const QString &sid : entry.sourceIds) {
                if (!existing.sourceIds.contains(sid))
                    existing.sourceIds.append(sid);
            }
            for (auto it = entry.benchmarks.constBegin(); it != entry.benchmarks.constEnd(); ++it)
                existing.benchmarks.insert(it.key(), it.value());
            if (entry.speed.outputTps > 0.0) existing.speed.outputTps = entry.speed.outputTps;
            if (entry.speed.ttftMs > 0.0) existing.speed.ttftMs = entry.speed.ttftMs;
            if (entry.speed.verbosityFactor > 0.0) existing.speed.verbosityFactor = entry.speed.verbosityFactor;
            if (!entry.defaultEffort.isEmpty()) existing.defaultEffort = entry.defaultEffort;
            if (!entry.supportedEfforts.isEmpty()) existing.supportedEfforts = entry.supportedEfforts;
            for (auto eit = entry.effortOverrides.constBegin(); eit != entry.effortOverrides.constEnd(); ++eit)
                existing.effortOverrides.insert(eit.key(), eit.value());
            // Preserve explicit free/subscription classification when merging payg API pricing.
            if (entry.billing.mode == QLatin1String("free") || entry.billing.mode == QLatin1String("subscription")
                || existing.billing.mode == QLatin1String("payg") || existing.billing.mode.isEmpty()) {
                existing.billing = entry.billing;
            } else {
                if (entry.billing.inputPer1mUsd > 0.0) existing.billing.inputPer1mUsd = entry.billing.inputPer1mUsd;
                if (entry.billing.outputPer1mUsd > 0.0) existing.billing.outputPer1mUsd = entry.billing.outputPer1mUsd;
                if (entry.billing.cachePer1mUsd > 0.0) existing.billing.cachePer1mUsd = entry.billing.cachePer1mUsd;
            }
            if (!entry.notes.isEmpty()) existing.notes = entry.notes;
            return;
        }
    }
    m_models.append(entry);
}

void ModelCatalog::mergeCatalog(const ModelCatalog &other)
{
    for (auto it = other.m_benchmarkScales.constBegin(); it != other.m_benchmarkScales.constEnd(); ++it)
        m_benchmarkScales.insert(it.key(), it.value());
    for (const CatalogSource &s : other.m_sources)
        upsertSource(s);
    for (const ModelEntry &m : other.m_models)
        upsertModel(m);
    if (!other.m_updated.isEmpty())
        m_updated = other.m_updated;
}

void ModelCatalog::setBenchmarkScale(const QString &metric, double floor, double frontier)
{
    if (!metric.isEmpty() && frontier > floor)
        m_benchmarkScales.insert(metric, { floor, frontier });
}

double ModelCatalog::defaultTrustForKind(const QString &kind)
{
    const QString k = kind.trimmed().toLower();
    if (k == QLatin1String("artificial_analysis_api")) return 1.00;
    if (k == QLatin1String("local_override")) return 1.00;
    if (k == QLatin1String("external_snapshot")) return 0.95;
    if (k == QLatin1String("vendor_report")) return 0.72;
    return 0.80; // bundled_prior or unknown
}

double ModelCatalog::sourceTrustFor(const ModelEntry *model) const
{
    if (!model || model->sourceIds.isEmpty())
        return 0.80;
    double sum = 0.0;
    int count = 0;
    for (const QString &sid : model->sourceIds) {
        for (const CatalogSource &s : m_sources) {
            if (s.id == sid) {
                sum += (s.trustWeight >= 0.0) ? s.trustWeight : defaultTrustForKind(s.kind);
                ++count;
                break;
            }
        }
    }
    return count > 0 ? std::clamp(sum / double(count), 0.0, 1.0) : 0.80;
}

int ModelCatalog::mergeArtificialAnalysisV2(const QJsonDocument &doc, const QString &sourceUrl,
                                            const QString &fetchedDate, QString *error)
{
    QJsonArray items;
    if (doc.isObject() && doc.object().value(QStringLiteral("data")).isArray())
        items = doc.object().value(QStringLiteral("data")).toArray();
    else if (doc.isArray())
        items = doc.array();
    else {
        if (error) *error = QStringLiteral("Invalid Artificial Analysis v2 payload: expected data[]");
        return -1;
    }

    const QString today = fetchedDate.isEmpty() ? QDate::currentDate().toString(Qt::ISODate) : fetchedDate;
    CatalogSource src;
    src.id = QStringLiteral("artificial-analysis-api");
    src.name = QStringLiteral("Artificial Analysis Data API v2");
    src.kind = QStringLiteral("artificial_analysis_api");
    src.url = sourceUrl.isEmpty() ? QStringLiteral("https://artificialanalysis.ai/api/v2/language/models") : sourceUrl;
    src.fetchedAt = today;
    src.attribution = QStringLiteral("Powered by Artificial Analysis (https://artificialanalysis.ai)");
    upsertSource(src);

    int merged = 0;
    for (const QJsonValue &v : items) {
        if (!v.isObject())
            continue;
        const QJsonObject o = v.toObject();
        const QString slug = o.value(QStringLiteral("slug")).toString().trimmed();
        const QString name = o.value(QStringLiteral("name")).toString(slug).trimmed();
        if (slug.isEmpty())
            continue;

        const QJsonObject creator = o.value(QStringLiteral("model_creator")).toObject();
        const QString provider = creator.value(QStringLiteral("slug")).toString(
            creator.value(QStringLiteral("name")).toString(QStringLiteral("unknown"))).toLower();

        ModelEntry entry;
        // Reuse existing catalog id when slug matches an alias.
        if (const ModelEntry *existing = resolve(provider, slug)) {
            entry.id = existing->id;
            entry.defaultEffort = existing->defaultEffort;
        } else {
            entry.id = slug;
        }
        entry.provider = provider;
        entry.displayName = name;
        entry.aliases = { slug };
        entry.sourceIds = { src.id };

        const QJsonObject evals = o.value(QStringLiteral("evaluations")).toObject();
        if (evals.value(QStringLiteral("artificial_analysis_intelligence_index")).isDouble()) {
            const double val = normScore(evals.value(QStringLiteral("artificial_analysis_intelligence_index")).toDouble());
            entry.benchmarks.insert(QStringLiteral("aa_intelligence"), val);
        }
        if (evals.value(QStringLiteral("artificial_analysis_coding_index")).isDouble()) {
            const double val = normScore(evals.value(QStringLiteral("artificial_analysis_coding_index")).toDouble());
            entry.benchmarks.insert(QStringLiteral("aa_coding_agent"), val);
        }
        if (evals.value(QStringLiteral("artificial_analysis_math_index")).isDouble()) {
            const double val = normScore(evals.value(QStringLiteral("artificial_analysis_math_index")).toDouble());
            entry.benchmarks.insert(QStringLiteral("reasoning"), val);
        }

        const double tps = o.value(QStringLiteral("median_output_tokens_per_second")).toDouble(0.0);
        const double ttftSec = o.value(QStringLiteral("median_time_to_first_token_seconds")).toDouble(0.0);
        entry.speed.outputTps = tps;
        entry.speed.ttftMs = ttftSec > 0.0 ? ttftSec * 1000.0 : 0.0;

        const QJsonObject pricing = o.value(QStringLiteral("pricing")).toObject();
        entry.billing.mode = QStringLiteral("payg");
        entry.billing.inputPer1mUsd = pricing.value(QStringLiteral("price_1m_input_tokens")).toDouble(0.0);
        entry.billing.outputPer1mUsd = pricing.value(QStringLiteral("price_1m_output_tokens")).toDouble(0.0);
        entry.billing.cachePer1mUsd = pricing.value(QStringLiteral("price_1m_cache_read_tokens")).toDouble(0.0);
        if (entry.billing.inputPer1mUsd == 0.0 && entry.billing.outputPer1mUsd == 0.0
            && pricing.value(QStringLiteral("price_1m_blended_3_to_1")).toDouble(0.0) > 0.0) {
            const double blended = pricing.value(QStringLiteral("price_1m_blended_3_to_1")).toDouble();
            entry.billing.inputPer1mUsd = blended;
            entry.billing.outputPer1mUsd = blended;
        }

        upsertModel(entry);
        ++merged;
    }
    m_updated = today;
    return merged;
}

int ModelCatalog::mergeExternalBenchmarks(const QJsonObject &doc, const QString &defaultSourceId,
                                          const QString &defaultSourceName, const QString &defaultAttribution,
                                          QString *error)
{
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    CatalogSource src;
    if (doc.value(QStringLiteral("source")).isObject()) {
        src = CatalogSource::fromJson(doc.value(QStringLiteral("source")).toObject());
    } else {
        src.id = defaultSourceId;
        src.name = defaultSourceName;
        src.kind = QStringLiteral("external_snapshot");
        src.fetchedAt = today;
        src.attribution = defaultAttribution;
    }
    if (src.id.isEmpty())
        src.id = QStringLiteral("external-snapshot");
    if (src.attribution.isEmpty())
        src.attribution = QStringLiteral("External benchmark snapshot");
    upsertSource(src);

    int merged = 0;
    const QJsonValue mv = doc.value(QStringLiteral("models"));
    if (mv.isObject()) {
        const QJsonObject mo = mv.toObject();
        for (auto it = mo.constBegin(); it != mo.constEnd(); ++it) {
            if (!it.value().isObject())
                continue;
            const QJsonObject scores = it.value().toObject();
            ModelEntry e;
            if (const ModelEntry *existing = resolve(QString(), it.key()))
                e.id = existing->id;
            else {
                e.id = it.key();
                e.provider = QStringLiteral("unknown");
                e.displayName = it.key();
                e.aliases = { it.key() };
            }
            e.sourceIds = { src.id };
            e.speed.outputTps = 0.0;
            e.speed.ttftMs = 0.0;
            e.speed.verbosityFactor = 0.0;
            e.billing.mode.clear();
            for (auto sit = scores.constBegin(); sit != scores.constEnd(); ++sit) {
                if (sit.value().isDouble())
                    e.benchmarks.insert(sit.key(), normScore(sit.value().toDouble()));
            }
            upsertModel(e);
            ++merged;
        }
    } else if (mv.isArray()) {
        for (const QJsonValue &v : mv.toArray()) {
            if (!v.isObject())
                continue;
            ModelEntry e = ModelEntry::fromJson(v.toObject());
            if (e.id.isEmpty())
                continue;
            if (!e.sourceIds.contains(src.id))
                e.sourceIds.append(src.id);
            upsertModel(e);
            ++merged;
        }
    } else {
        if (error) *error = QStringLiteral("Invalid external benchmark snapshot: missing models");
        return -1;
    }

    m_updated = today;
    return merged;
}

const ModelEntry *ModelCatalog::findById(const QString &id) const
{
    for (const ModelEntry &m : m_models) {
        if (m.id == id)
            return &m;
    }
    return nullptr;
}

const ModelEntry *ModelCatalog::resolve(const QString &agent, const QString &model) const
{
    const QString mNorm = normKey(model);
    const QString combined = (!agent.isEmpty() && !model.isEmpty())
        ? normKey(agent + QLatin1Char('/') + model)
        : QString();

    // 1. Exact ID match.
    for (const ModelEntry &e : m_models) {
        const QString eid = normKey(e.id);
        if (!mNorm.isEmpty() && eid == mNorm)
            return &e;
        if (!combined.isEmpty() && eid == combined)
            return &e;
    }
    // 2. Exact alias match.
    for (const ModelEntry &e : m_models) {
        for (const QString &a : e.aliases) {
            const QString an = normKey(a);
            if (!combined.isEmpty() && an == combined)
                return &e;
            if (!mNorm.isEmpty() && an == mNorm)
                return &e;
        }
    }
    // 3. Longest normalized substring match (prevents "deepseek-flash" stealing "deepseek-flash-free").
    const ModelEntry *best = nullptr;
    int bestLen = 0;
    for (const ModelEntry &e : m_models) {
        QStringList candidates = e.aliases;
        candidates << e.id;
        for (const QString &c : candidates) {
            const QString cn = normKey(c);
            if (cn.isEmpty())
                continue;
            const bool match = (!mNorm.isEmpty() && (mNorm.contains(cn) || cn.contains(mNorm)));
            if (match && cn.size() > bestLen) {
                bestLen = cn.size();
                best = &e;
            }
        }
    }
    return best;
}

QStringList ModelCatalog::attributionsFor(const QStringList &sourceIds) const
{
    QStringList out;
    for (const CatalogSource &s : m_sources) {
        if ((sourceIds.isEmpty() || sourceIds.contains(s.id)) && !s.attribution.isEmpty()) {
            if (!out.contains(s.attribution))
                out << s.attribution;
        }
    }
    return out;
}

QStringList ModelCatalog::allAttributions() const
{
    return attributionsFor({});
}

QString ModelCatalog::defaultUserCatalogPath()
{
    QString err;
    const QString root = goals::dataRoot(&err);
    if (root.isEmpty())
        return QString();
    return root + QStringLiteral("/benchmarks/model-catalog.json");
}

QString ModelCatalog::bundledCatalogPath()
{
    const QString appDir = QFileInfo(QCoreApplication::applicationFilePath()).absolutePath();
    const QStringList probes = {
        appDir + QStringLiteral("/../share/zabot-orq/model-catalog.json"), // installed
        appDir + QStringLiteral("/share/zabot-orq/model-catalog.json"),    // build folder
        appDir + QStringLiteral("/../docs/benchmarks/model-catalog.json"),
        appDir + QStringLiteral("/../../docs/benchmarks/model-catalog.json"),
        QDir::currentPath() + QStringLiteral("/docs/benchmarks/model-catalog.json"),
    };
    for (const QString &p : probes) {
        const QString clean = QDir::cleanPath(p);
        if (QFileInfo::exists(clean))
            return clean;
    }
    return QString();
}

} // namespace zabot::router
