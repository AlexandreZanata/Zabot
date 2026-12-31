#include "Offer.h"

#include "../AcpClient.h"

#include <QDateTime>

namespace zabot::dev {

namespace {

constexpr int kMethodNotFound = -32601;

bool isModel(const QJsonObject &option)
{
    return option.value("id").toString() == QLatin1String("model") || option.value("category").toString() == QLatin1String("model");
}

bool isEffort(const QJsonObject &option)
{
    const QString id = option.value("id").toString();
    return option.value("category").toString() == QLatin1String("thought_level") || id.contains(QLatin1String("effort"))
            || id.contains(QLatin1String("reasoning"));
}

QJsonObject with(QJsonObject model, const QJsonObject &more)
{
    for (auto it = more.begin(); it != more.end(); ++it)
        model.insert(it.key(), it.value());
    return model;
}

} // namespace

OfferReader::OfferReader(AcpClient *client) : QObject(client), m_client(client)
{
    connect(client, &AcpClient::configOptionsReady, this, [this](const QVariantList &options, const QVariantList &) { start(QJsonArray::fromVariantList(options)); });
    connect(client, &AcpClient::sessionReady, this, &OfferReader::next);
}

QJsonObject OfferReader::accepted(const QJsonArray &configOptions)
{
    QJsonArray efforts;
    QString now;
    bool ultracode = false;
    for (const QJsonValue &v : configOptions) {
        const QJsonObject o = v.toObject();
        const QJsonArray values = o.value("options").toArray();
        if (o.value("id").toString() == QLatin1String("ultracode")) {
            for (const QJsonValue &x : values)
                ultracode = ultracode || x.toObject().value("value").toString() == QLatin1String("on");
        } else if (efforts.isEmpty() && !isModel(o) && isEffort(o)) {
            now = o.value("currentValue").toString();
            for (const QJsonValue &x : values) {
                // "default" is what happens when nobody chooses, which the screen already offers.
                const QString id = x.toObject().value("value").toString();
                if (id != QLatin1String("default"))
                    efforts.append(QJsonObject{ { "id", id }, { "title", x.toObject().value("name") } });
            }
        }
    }
    return { { "efforts", efforts }, { "effort", now == QLatin1String("default") ? QString() : now }, { "ultracode", ultracode } };
}

void OfferReader::start(const QJsonArray &configOptions)
{
    m_default = with({ { "id", "" }, { "title", "" }, { "description", "" } }, accepted(configOptions));
    for (const QJsonValue &v : configOptions) {
        const QJsonObject o = v.toObject();
        if (!isModel(o))
            continue;
        m_optionId = o.value("id").toString();
        m_current = o.value("currentValue").toString();
        for (const QJsonValue &x : o.value("options").toArray()) {
            const QJsonObject m{ { "id", x.toObject().value("value") }, { "title", x.toObject().value("name") }, { "description", x.toObject().value("description").toString() } };
            const QString id = m.value("id").toString();
            if (id == m_current)
                m_default.insert("title", id == QLatin1String("default") && !m.value("description").toString().isEmpty() ? m.value("description") : m.value("title"));
            if (id != QLatin1String("default") || id != m_current)
                m_models << m;
        }
        return;
    }
}

void OfferReader::next()
{
    if (m_at >= m_models.size()) {
        emit finished();
        return;
    }
    m_client->setConfigOption(m_optionId, m_models.at(m_at).value("id"), [this](const QJsonArray &options, const QJsonObject &error) {
        if (error.value("code").toInt() == kMethodNotFound) {
            m_at = int(m_models.size()); // the agent cannot change models in a session: the list alone has to do
        } else if (!error.isEmpty()) {
            m_models.removeAt(m_at); // this account may not use it, and a team with it could not work
        } else {
            m_models[m_at] = with(m_models.at(m_at), accepted(options));
            ++m_at;
        }
        next();
    });
}

QJsonObject OfferReader::offer() const
{
    QJsonArray models{ m_default };
    for (const QJsonObject &m : m_models)
        models.append(m);
    return { { "models", models }, { "asked_at_ms", QDateTime::currentMSecsSinceEpoch() } };
}

} // namespace zabot::dev
