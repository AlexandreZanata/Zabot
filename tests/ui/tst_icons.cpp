// Qt SVG ignores <clipPath>, so the spots of the planets used to spill out of their round shape.

#include "../../src/core/ImageProviders.h"

#include <QtTest>

#include <cmath>

using namespace zabot;

class TstIcons : public QObject
{
    Q_OBJECT
private slots:
    void planetsStayRound_data();
    void planetsStayRound();
    void logosKeepTheirShape();
};

void TstIcons::planetsStayRound_data()
{
    // The outline that each file cuts at, in its 64 × 64 drawing.
    QTest::addColumn<QPointF>("center");
    QTest::addColumn<double>("radius");
    for (const char *name : { "flabot", "dados", "midia", "texto", "despesas" })
        QTest::newRow(name) << QPointF(32, 32) << 27.0;
    QTest::newRow("lancamentos") << QPointF(32, 34.5) << 25.5;
}

void TstIcons::planetsStayRound()
{
    QFETCH(QPointF, center);
    QFETCH(double, radius);
    const QString name = QString::fromLatin1(QTest::currentDataTag());
    AvatarImageProvider avatars;
    for (const char *tint : { "native", "22c55e" }) {
        const QImage img = avatars.requestImage(QStringLiteral("%1/%2/body").arg(name, QLatin1String(tint)), nullptr, QSize(128, 128));
        QCOMPARE(img.size(), QSize(128, 128));
        int inside = 0;
        for (int y = 0; y < 128; ++y) {
            for (int x = 0; x < 128; ++x) {
                const QPointF at((x + 0.5) / 2, (y + 0.5) / 2);
                const double away = std::hypot(at.x() - center.x(), at.y() - center.y());
                const bool moon = name == QLatin1String("lancamentos") && std::hypot(at.x() - 51.6, at.y() - 6.9) < 5.4;
                if (away < radius - 1) {
                    ++inside;
                    QVERIFY2(qAlpha(img.pixel(x, y)) == 255, qPrintable(QStringLiteral("hole at %1,%2").arg(x).arg(y)));
                } else if (away > radius + 1 && !moon) {
                    QVERIFY2(qAlpha(img.pixel(x, y)) == 0, qPrintable(QStringLiteral("spill at %1,%2").arg(x).arg(y)));
                }
            }
        }
        QVERIFY(inside > 7000);
    }
}

void TstIcons::logosKeepTheirShape()
{
    // The logo of OpenCode is taller than wide: 240 × 300.
    IconImageProvider icons;
    const QImage img = icons.requestImage(QStringLiteral("logo-opencode/ffffff"), nullptr, QSize(100, 100));
    int first = 100, last = -1;
    for (int x = 0; x < 100; ++x) {
        if (qAlpha(img.pixel(x, 5)) > 200) {
            first = qMin(first, x);
            last = x;
        }
    }
    QVERIFY2(qAbs((last - first + 1) - 80) <= 1, qPrintable(QStringLiteral("%1 to %2").arg(first).arg(last)));
}

QTEST_MAIN(TstIcons)
#include "tst_icons.moc"
