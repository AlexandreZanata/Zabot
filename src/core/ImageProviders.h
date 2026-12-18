#pragma once

#include <QObject>
#include <QQuickImageProvider>
#include <QImage>
#include <QRectF>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace zabot {

// Serves image://icon/<name>/<rrggbb> from the recovered SVG icons and logos.
class IconImageProvider : public QQuickImageProvider
{
public:
    IconImageProvider();
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

    static QString iconPath(const QString &name);
};

// Serves image://avatar/<icon>/<tint>/<body|eyes> from the recovered avatar SVGs.
class AvatarImageProvider : public QQuickImageProvider
{
public:
    AvatarImageProvider();
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};

// Context property "Avatars".
class AvatarsSingleton : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList icons READ icons CONSTANT)
    Q_PROPERTY(QVariantList palette READ palette CONSTANT)
public:
    explicit AvatarsSingleton(QObject *parent = nullptr);
    QVariantList icons() const;
    QVariantList palette() const;
    Q_INVOKABLE QString nativeColor(const QString &icon) const;
    Q_INVOKABLE QRectF eyes(const QString &icon) const;

private:
    QVariantList m_icons;
    QVariantList m_palette;
};

} // namespace zabot
