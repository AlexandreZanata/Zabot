#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace zabot {

// Context property "Markdown" (C++ type MarkdownSupport): markdown -> blocks, plain text,
// syntax highlight, image URL policy and Mermaid diagram metadata.
class MarkdownSupport : public QObject
{
    Q_OBJECT
public:
    explicit MarkdownSupport(QObject *parent = nullptr);

    Q_INVOKABLE QVariantList blocks(const QString &text) const;
    Q_INVOKABLE QString plainText(const QString &text) const;
    Q_INVOKABLE void highlight(QObject *textDocument, const QString &language, const QVariantMap &colors) const;
    Q_INVOKABLE QVariantMap diagram(const QString &source, int fontSize = 12) const;
    Q_INVOKABLE QString imageUrl(const QString &source, const QString &baseDir) const;
    Q_INVOKABLE bool isWebLink(const QString &source) const;

private:
    static QVariantList parseBlocks(const QString &text);
};

} // namespace zabot
