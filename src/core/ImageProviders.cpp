#include "ImageProviders.h"
#include "Util.h"

#include <QFile>
#include <QPainter>
#include <QRegularExpression>
#include <QSvgRenderer>

namespace zabot {

// Qt SVG ignores <clipPath> (SVG Tiny 1.2), so what an icon cuts off would spill out of its outline: the planets lost
// their round shape. It does support <mask>, and a white mask of the same shape cuts the same way.
static QImage paintSvg(QByteArray svg, const QSize &pixels)
{
    svg.replace("<clipPath ", "<mask fill=\"#ffffff\" ");
    svg.replace("</clipPath>", "</mask>");
    svg.replace("clip-path=\"", "mask=\"");
    QImage img(pixels, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QSvgRenderer renderer(svg);
    renderer.setAspectRatioMode(Qt::KeepAspectRatio); // some logos are not square
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    renderer.render(&p, QRectF(QPointF(0, 0), pixels));
    return img;
}

IconImageProvider::IconImageProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

QString IconImageProvider::iconPath(const QString &name)
{
    QString base = name;
    QString dir = QStringLiteral("icons");
    if (base.startsWith("logo-")) {
        base = base.mid(5);
        dir = QStringLiteral("logos");
    }
    const QStringList candidates = {
        QStringLiteral(":/assets/icons/%1.svg").arg(base),
        QStringLiteral(":/assets/logos/%1.svg").arg(base),
        QStringLiteral(":/assets/%1/%2.svg").arg(dir, base)
    };
    for (const QString &c : candidates) {
        if (QFile::exists(c))
            return c;
    }
    return QString();
}

QImage IconImageProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    const int slash = id.lastIndexOf('/');
    const QString name = slash < 0 ? id : id.left(slash);
    QString hex = slash < 0 ? QStringLiteral("ffffff") : id.mid(slash + 1);
    hex.remove('#'); if (hex.size() > 6) hex = hex.right(6);
    if (hex.size() != 6)
        hex = QStringLiteral("ffffff");

    int w = requestedSize.width() > 0 ? requestedSize.width() : 24;
    int h = requestedSize.height() > 0 ? requestedSize.height() : w;

    const QString path = iconPath(name);
    QByteArray svg;
    if (!path.isEmpty())
        svg = readResource(path);
    if (svg.isEmpty()) {
        QImage empty(w, h, QImage::Format_ARGB32_Premultiplied);
        empty.fill(Qt::transparent);
        if (size) *size = QSize(w, h);
        return empty;
    }

    svg.replace("currentColor", ("#" + hex).toUtf8());
    const QImage img = paintSvg(svg, QSize(w, h));
    if (size) *size = img.size();
    return img;
}

// ---------------------------------------------------------------------------

AvatarImageProvider::AvatarImageProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

static QString avatarSource(const QString &icon)
{
    return QStringLiteral(":/assets/icons/%1.svg").arg(icon);
}

QImage AvatarImageProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    // id = icon/tint/layer
    const QStringList parts = id.split('/');
    const QString icon = parts.value(0, QStringLiteral("flabot"));
    const QString tint = parts.value(1, QStringLiteral("native"));
    const QString layer = parts.value(2, QStringLiteral("body"));

    int w = requestedSize.width() > 0 ? requestedSize.width() : 64;
    int h = requestedSize.height() > 0 ? requestedSize.height() : w;

    QString svg = QString::fromUtf8(readResource(avatarSource(icon)));
    if (svg.isEmpty()) {
        QImage empty(w, h, QImage::Format_ARGB32_Premultiplied);
        empty.fill(Qt::transparent);
        if (size) *size = QSize(w, h);
        return empty;
    }

    const QString eyesStart = QStringLiteral("<g id=\"%1-eyes\"").arg(icon);
    const int eyesIdx = svg.indexOf(eyesStart);

    QString out;
    if (layer == QLatin1String("eyes")) {
        if (eyesIdx < 0) {
            out = QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 64 64\"/>");
        } else {
            // Find the matching closing </g> for the eyes group.
            int depth = 0;
            int pos = eyesIdx;
            int end = -1;
            const QRegularExpression tagRe(QStringLiteral("<g\\b|</g>"));
            auto it = tagRe.globalMatch(svg, eyesIdx);
            while (it.hasNext()) {
                const auto m = it.next();
                if (m.captured(0) == QLatin1String("</g>")) {
                    --depth;
                    if (depth == 0) {
                        end = m.capturedEnd();
                        break;
                    }
                } else {
                    ++depth;
                }
            }
            const QString group = end > 0 ? svg.mid(eyesIdx, end - eyesIdx) : QString();
            out = QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 64 64\" width=\"64\" height=\"64\" fill=\"none\">%1</svg>").arg(group);
        }
    } else {
        // Body: drop the eyes group, then apply the tint when requested.
        QString body = svg;
        if (eyesIdx >= 0) {
            int depth = 0;
            int end = -1;
            const QRegularExpression tagRe(QStringLiteral("<g\\b|</g>"));
            auto it = tagRe.globalMatch(body, eyesIdx);
            while (it.hasNext()) {
                const auto m = it.next();
                if (m.captured(0) == QLatin1String("</g>")) {
                    --depth;
                    if (depth == 0) { end = m.capturedEnd(); break; }
                } else {
                    ++depth;
                }
            }
            if (end > 0)
                body.remove(eyesIdx, end - eyesIdx);
        }
        if (tint != QLatin1String("native") && tint.size() == 6) {
            const QColor base("#" + tint);
            const QColor dark = base.darker(130);
            const QString baseHex = base.name(QColor::HexRgb);
            const QString darkHex = dark.name(QColor::HexRgb);
            auto recolor = [&](const QString &groupId, const QString &colorHex) {
                const QString marker = QStringLiteral("<g id=\"%1-%2\"").arg(icon, groupId);
                const int begin = body.indexOf(marker);
                if (begin < 0)
                    return;
                int depth = 0, end = -1;
                const QRegularExpression tagRe(QStringLiteral("<g\\b|</g>"));
                auto it = tagRe.globalMatch(body, begin);
                while (it.hasNext()) {
                    const auto m = it.next();
                    if (m.captured(0) == QLatin1String("</g>")) {
                        --depth;
                        if (depth == 0) { end = m.capturedEnd(); break; }
                    } else {
                        ++depth;
                    }
                }
                if (end < 0) return;
                QString group = body.mid(begin, end - begin);
                group.replace(QRegularExpression(QStringLiteral("fill=\"#[0-9A-Fa-f]{6}\"")),
                              QStringLiteral("fill=\"%1\"").arg(colorHex));
                body.replace(begin, end - begin, group);
            };
            recolor(QStringLiteral("body"), baseHex);
            recolor(QStringLiteral("details"), darkHex);
        }
        out = body;
    }

    const QImage img = paintSvg(out.toUtf8(), QSize(w, h));
    if (size) *size = img.size();
    return img;
}

// ---------------------------------------------------------------------------

AvatarsSingleton::AvatarsSingleton(QObject *parent) : QObject(parent)
{
    const QStringList names = { "flabot", "design", "despesas", "lancamentos", "midia", "dados", "texto" };
    for (const QString &n : names) {
        if (QFile::exists(avatarSource(n)))
            m_icons << n;
    }
    m_palette = QVariantList{
        "#fc5f4d", "#f97316", "#f59e0b", "#fbbf24", "#84cc16", "#22c55e",
        "#10b981", "#14b8a6", "#06b6d4", "#0ea5e9", "#3b82f6", "#6366f1",
        "#8b5cf6", "#a855f7", "#d946ef", "#ec4899", "#f43f5e", "#64748b"
    };
}

QVariantList AvatarsSingleton::icons() const { return m_icons; }
QVariantList AvatarsSingleton::palette() const { return m_palette; }

QString AvatarsSingleton::nativeColor(const QString &icon) const
{
    const QString svg = QString::fromUtf8(readResource(avatarSource(icon)));
    const QRegularExpression re(QStringLiteral("<g id=\"%1-body\"[^>]*>\\s*<[^>]*fill=\"(#[0-9A-Fa-f]{6})\"").arg(QRegularExpression::escape(icon)));
    const auto m = re.match(svg);
    if (m.hasMatch())
        return m.captured(1).toLower();
    return QStringLiteral("#fc5f4d");
}

QRectF AvatarsSingleton::eyes(const QString &icon) const
{
    static const QHash<QString, QRectF> rects = {
        { "flabot",      QRectF(0.395, 0.258, 0.272, 0.158) },
        { "design",      QRectF(0.360, 0.250, 0.270, 0.150) },
        { "despesas",    QRectF(0.286, 0.388, 0.440, 0.210) },
        { "lancamentos", QRectF(0.372, 0.297, 0.344, 0.152) },
        { "midia",       QRectF(0.329, 0.200, 0.358, 0.200) },
        { "dados",       QRectF(0.330, 0.240, 0.344, 0.110) },
        { "texto",       QRectF(0.380, 0.230, 0.310, 0.160) }
    };
    return rects.value(icon, QRectF(0.38, 0.25, 0.24, 0.15));
}

} // namespace zabot
