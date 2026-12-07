#include "media.h"

#include <QJsonArray>
#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

class TestMedia : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void detailsRoundTripWithoutTheUrl()
    {
        MediaItem item;
        item.key = u"nasa-1"_s;
        item.sourceId = u"iss1"_s;
        item.kind = u"video"_s;
        item.url = QUrl(u"https://example.org/a.mp4"_s);
        item.title = u"Earth"_s;
        item.sourceUrl = QUrl(u"https://images.nasa.gov/details/iss1"_s);
        item.region = u"Orbit"_s;
        item.attribution = u"NASA"_s;
        item.size = QSize(1920, 1080);
        item.faces = { QRectF(0.1, 0.2, 0.3, 0.4) };
        const QJsonObject details = item.details();
        QVERIFY(!details.contains("url"_L1));
        const MediaItem back = MediaItem::fromDetails(u"nasa-1"_s, details);
        QCOMPARE(back.key, item.key);
        QCOMPARE(back.sourceId, item.sourceId);
        QCOMPARE(back.kind, u"video"_s);
        QCOMPARE(back.title, item.title);
        QCOMPARE(back.sourceUrl, item.sourceUrl);
        QCOMPARE(back.region, item.region);
        QCOMPARE(back.attribution, item.attribution);
        QCOMPARE(back.size, item.size);
        QCOMPARE(back.faces, item.faces);
        QVERIFY(back.url.isEmpty());
        QVERIFY(!back.measured);
        QVERIFY(!details.contains("measured"_L1));
        // A size read from the file is marked so; the larger copy is not kept.
        item.measured = true;
        item.fullUrl = QUrl(u"https://example.org/full.jpg"_s);
        item.fullSize = QSize(8000, 4000);
        const MediaItem measured = MediaItem::fromDetails(u"nasa-1"_s, item.details());
        QVERIFY(measured.measured);
        QVERIFY(measured.fullUrl.isEmpty());
        QVERIFY(measured.fullSize.isEmpty());
    }

    void oddDetailsFallBackToAnImage()
    {
        const MediaItem item = MediaItem::fromDetails(u"k"_s,
            { { u"kind"_s, u"audio"_s }, { u"faces"_s, QJsonArray { QJsonArray { 1, 2 }, 3 } } });
        QCOMPARE(item.kind, u"image"_s);
        QVERIFY(item.faces.isEmpty());
        QCOMPARE(item.size, QSize(0, 0));
    }
};

QTEST_GUILESS_MAIN(TestMedia)
#include "test_media.moc"
