#pragma once

#include <QAbstractListModel>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace zabot::ui {

// One open session: the messages, and what the agents are saying right now. The text that arrives is cut into
// paragraphs, so a long answer never makes the screen draw everything again.
class DevSessionModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QString sessionId READ sessionId WRITE setSessionId NOTIFY sessionIdChanged)
    Q_PROPERTY(bool loaded READ loaded NOTIFY infoChanged)
    Q_PROPERTY(QVariantMap info READ info NOTIFY infoChanged)
    Q_PROPERTY(QVariantList team READ team NOTIFY infoChanged)
    Q_PROPERTY(QVariantList approvals READ approvals NOTIFY infoChanged)
    Q_PROPERTY(QVariantList tasks READ tasks NOTIFY infoChanged)
    Q_PROPERTY(QVariantList tools READ tools NOTIFY liveChanged)
    Q_PROPERTY(QString thought READ thought NOTIFY liveChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role { KindRole = Qt::UserRole + 1, TextRole, DetailsRole, TimeRole };

    explicit DevSessionModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString sessionId() const { return m_id; }
    void setSessionId(const QString &id);
    bool loaded() const { return m_loaded; }
    QVariantMap info() const { return m_info; }
    QVariantList team() const { return m_team; }
    QVariantList approvals() const { return m_approvals; }
    QVariantList tasks() const { return m_tasks; }
    QVariantList tools() const { return m_tools; }
    QString thought() const { return m_thought; }
    int count() const { return int(m_rows.size()); }

    Q_INVOKABLE void refresh();

    // Where the text can be cut: after the last blank line outside a code block. 0 = nowhere yet.
    static qsizetype settledLength(const QString &text);

signals:
    void sessionIdChanged();
    void infoChanged();
    void liveChanged();
    void countChanged();

private:
    // kind: owner, agent, notice, error; live = paragraph ready, writing = the paragraph that is arriving.
    struct Row {
        QString kind;
        QString text;
        QVariantMap details;
        double time = 0;
    };
    void onEvent(const QString &type, const QString &sessionId, const QVariantMap &payload);
    void use(const QJsonObject &answer);
    void addText(const QString &text);
    void insertRow(int at, const Row &row);
    void removeRows(int first, int count);
    int firstLive() const;

    QString m_id;
    bool m_loaded = false;
    bool m_asking = false;
    bool m_askAgain = false;
    double m_lastSeq = 0;
    QList<Row> m_rows;
    int m_stale = 0;         // live rows that the next message replaces
    QVariantMap m_info;
    QVariantList m_team;
    QVariantList m_approvals;
    QVariantList m_tasks;
    QVariantList m_tools;
    QString m_thought;
};

} // namespace zabot::ui
