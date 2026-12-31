#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>

namespace zabot {
class AcpClient;
}

namespace zabot::dev {

// Which models an agent offers in one account, and what each of them accepts. Efforts differ from model to model, and an
// agent only tells those of the model that is on: the reader puts each model on in turn, in a session that gets no
// prompt, so nothing of the quota is spent.
//
// offer() = {models:[{id, title, description, efforts:[{id, title}], effort, ultracode}], asked_at_ms}. The first model
// has an empty id and stands for "whatever the agent uses when nobody chooses". `effort` is the one in use when nobody
// chooses, empty when the agent has no name for it.
class OfferReader : public QObject {
    Q_OBJECT
public:
    explicit OfferReader(AcpClient *client); // the client owns it
    QJsonObject offer() const;
    bool hasModels() const { return !m_models.isEmpty(); }

    // What the options say about the model that is on: efforts, effort and ultracode.
    static QJsonObject accepted(const QJsonArray &configOptions);

signals:
    void finished();

private:
    void start(const QJsonArray &configOptions);
    void next();

    AcpClient *m_client;
    QString m_optionId;
    QString m_current;
    QList<QJsonObject> m_models; // the ones of the agent, in its order
    QJsonObject m_default;
    int m_at = 0;
};

} // namespace zabot::dev
