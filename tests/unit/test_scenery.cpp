#include "endpoints.h"
#include "scenery.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

const QStringList origins = Endpoints().downloadOrigins;

QJsonObject rendition(int height, const QString &codec = u"vp9"_s, double bytes = 1e6)
{
    return { { u"url"_s, u"https://upload.wikimedia.org/a/%1p.%2.webm"_s.arg(height).arg(codec) },
        { u"codec"_s, codec }, { u"width"_s, height * 16 / 9 }, { u"height"_s, height },
        { u"bytes"_s, bytes } };
}

QJsonObject scene(const QString &id = u"waves"_s)
{
    return { { u"id"_s, id }, { u"title"_s, u"Waves"_s }, { u"place"_s, u"A beach"_s },
        { u"kind"_s, u"shore"_s }, { u"creator"_s, u"Someone"_s },
        { u"licence"_s, u"CC BY-SA 4.0"_s },
        { u"licence_url"_s, u"https://creativecommons.org/licenses/by-sa/4.0/"_s },
        { u"source_url"_s, u"https://commons.wikimedia.org/wiki/File:Waves.webm"_s },
        { u"thumbnail"_s, u"https://thumb.wikimedia.org/w/500px-Waves.webm.jpg"_s },
        { u"duration"_s, 40.0 }, { u"fps"_s, 30.0 },
        { u"renditions"_s, QJsonArray { rendition(1080), rendition(480) } } };
}

QByteArray catalogue(const QJsonArray &scenes, const QString &verified = u"2026-12-09"_s)
{
    return QJsonDocument(
        QJsonObject { { u"format"_s, 1 }, { u"verified"_s, verified }, { u"scenes"_s, scenes } })
        .toJson();
}

Scene sceneOf(const QList<QJsonObject> &copies, double duration = 40)
{
    QJsonObject object = scene();
    QJsonArray array;
    for (const QJsonObject &copy : copies)
        array.append(copy);
    object.insert(u"renditions"_s, array);
    object.insert(u"duration"_s, duration);
    QString problem;
    const std::optional<Catalogue> parsed
        = parseCatalogue(catalogue({ object }), origins, &problem);
    return parsed->scenes.first();
}

} // namespace

class TestScenery : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void theShippedCatalogueIsValid()
    {
        QFile file(QStringLiteral(AMBIENT_SOURCE_DIR "/data/scenery.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QString problem;
        const std::optional<Catalogue> shipped = parseCatalogue(file.readAll(), origins, &problem);
        QVERIFY2(shipped, qPrintable(problem));
        QCOMPARE(shipped->verified, u"2026-12-09"_s);
        QVERIFY(shipped->scenes.size() >= 8);
        int shores = 0;
        int water = 0;
        for (const Scene &entry : shipped->scenes) {
            QVERIFY(entry.sourceUrl.toString().startsWith(u"https://commons.wikimedia.org/"_s));
            QCOMPARE(entry.thumbnail.scheme(), u"https"_s);
            QVERIFY(entry.attribution().endsWith(u" · Wikimedia Commons"_s));
            shores += entry.kind == u"shore"_s;
            water += entry.kind != u"shore"_s;
            for (const Rendition &copy : entry.renditions) {
                QCOMPARE(copy.url.scheme(), u"https"_s);
                QCOMPARE(copy.url.host(), u"upload.wikimedia.org"_s);
            }
            // Every scene plays on a 1080p and a 4K television.
            QVERIFY(chooseRendition(entry, { 1920, 1080 }));
            QVERIFY(chooseRendition(entry, { 3840, 2160 }));
        }
        QVERIFY(shores >= 3);
        QVERIFY(water >= 3);
        // On a 4K screen: the original where it is VP9 and within the rate, else 1080p.
        QCOMPARE(
            chooseRendition(*shipped->find(u"delaneys-falls"_s), { 3840, 2160 })->size.height(),
            2160);
        const Rendition rialto
            = *chooseRendition(*shipped->find(u"rialto-beach-waves"_s), { 3840, 2160 });
        QCOMPARE(rialto.size.height(), 1080); // the original is 33 Mbit/s
        QCOMPARE(rialto.codec, u"vp9"_s);
        // AV1 at 2160 lines is not taken: many televisions decode it in software only.
        QCOMPARE(
            chooseRendition(*shipped->find(u"korkeakoski-waterfalls"_s), { 3840, 2160 })->codec,
            u"vp9"_s);
    }

    void aSceneIsReadWithItsCredits()
    {
        QString problem;
        const std::optional<Catalogue> parsed
            = parseCatalogue(catalogue({ scene(), scene(u"creek"_s) }), origins, &problem);
        QVERIFY2(parsed, qPrintable(problem));
        const Scene &waves = parsed->scenes.first();
        QCOMPARE(waves.id, u"waves"_s);
        QCOMPARE(waves.licence, u"CC BY-SA 4.0"_s);
        QCOMPARE(waves.attribution(), u"Someone · CC BY-SA 4.0 · Wikimedia Commons"_s);
        QCOMPARE(waves.renditions.size(), 2);
        QCOMPARE(waves.renditions.first().size, QSize(1920, 1080));
        QCOMPARE(waves.renditions.first().bitDepth, 8);
        QCOMPARE(parsed->find(u"creek"_s)->id, u"creek"_s);
        QVERIFY(!parsed->find(u"none"_s));
        QJsonObject deep = scene();
        QJsonObject ten = rendition(2160, u"av1"_s);
        ten.insert(u"bit_depth"_s, 10);
        deep.insert(u"renditions"_s, QJsonArray { ten });
        QCOMPARE(parseCatalogue(catalogue({ deep }), origins, &problem)
                     ->scenes.first()
                     .renditions.first()
                     .bitDepth,
            10);
    }

    void aWrongEntryFailsTheCatalogue_data()
    {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QJsonValue>("value");
        QTest::addColumn<QString>("problem");
        QTest::newRow("id") << u"id"_s << QJsonValue(u"Waves!"_s) << u"a scene has no valid id"_s;
        QTest::newRow("title") << u"title"_s << QJsonValue(u" "_s)
                               << u"a title, place or creator is missing (scene waves)"_s;
        QTest::newRow("place") << u"place"_s << QJsonValue(5)
                               << u"a title, place or creator is missing (scene waves)"_s;
        QTest::newRow("creator") << u"creator"_s << QJsonValue(QString(201, u'x'))
                                 << u"a title, place or creator is missing (scene waves)"_s;
        QTest::newRow("kind") << u"kind"_s << QJsonValue(u"desert"_s)
                              << u"the kind is not shore, stream or waterfall (scene waves)"_s;
        QTest::newRow("licence") << u"licence"_s << QJsonValue(u"CC BY-NC 4.0"_s)
                                 << u"the licence is not on the allow-list (scene waves)"_s;
        QTest::newRow("licence url")
            << u"licence_url"_s << QJsonValue(u"http://creativecommons.org/"_s)
            << u"the licence or source page is not an https URL (scene waves)"_s;
        QTest::newRow("source url")
            << u"source_url"_s << QJsonValue(u"https://"_s)
            << u"the licence or source page is not an https URL (scene waves)"_s;
        QTest::newRow("thumbnail")
            << u"thumbnail"_s << QJsonValue(u"https://example.org/a.jpg"_s)
            << u"the thumbnail is not https on an allowed origin (scene waves)"_s;
        QTest::newRow("duration") << u"duration"_s << QJsonValue(0)
                                  << u"the duration or frame rate is missing (scene waves)"_s;
        QTest::newRow("fps") << u"fps"_s << QJsonValue(u"30"_s)
                             << u"the duration or frame rate is missing (scene waves)"_s;
        QTest::newRow("no renditions") << u"renditions"_s << QJsonValue(QJsonArray())
                                       << u"there is no rendition (scene waves)"_s;
        QJsonObject http = rendition(1080);
        http.insert(u"url"_s, u"http://upload.wikimedia.org/a.webm"_s);
        QTest::newRow("rendition url")
            << u"renditions"_s << QJsonValue(QJsonArray { http })
            << u"a rendition's URL is not https on an allowed origin (scene waves)"_s;
        QTest::newRow("codec") << u"renditions"_s
                               << QJsonValue(QJsonArray { rendition(1080, u"theora"_s) })
                               << u"a rendition has an unknown codec (scene waves)"_s;
        QTest::newRow("bytes") << u"renditions"_s
                               << QJsonValue(QJsonArray { rendition(1080, u"vp9"_s, 0) })
                               << u"a rendition lacks its size or byte size (scene waves)"_s;
        QJsonObject depth = rendition(1080);
        depth.insert(u"bit_depth"_s, 12);
        QTest::newRow("depth") << u"renditions"_s << QJsonValue(QJsonArray { depth })
                               << u"a rendition has a bit depth other than 8 or 10 (scene waves)"_s;
    }

    void aWrongEntryFailsTheCatalogue()
    {
        QFETCH(QString, key);
        QFETCH(QJsonValue, value);
        QFETCH(QString, problem);
        QJsonObject entry = scene();
        entry.insert(key, value);
        QString found;
        QVERIFY(!parseCatalogue(catalogue({ entry }), origins, &found));
        QCOMPARE(found, problem);
    }

    void theCatalogueItselfIsChecked()
    {
        QString problem;
        QVERIFY(!parseCatalogue("[]", origins, &problem));
        QCOMPARE(problem, u"the catalogue is not of format 1"_s);
        QVERIFY(!parseCatalogue(catalogue({ scene() }, u"soon"_s), origins, &problem));
        QCOMPARE(problem, u"the catalogue has no verification date"_s);
        QVERIFY(!parseCatalogue(catalogue({ scene(), scene() }), origins, &problem));
        QCOMPARE(problem, u"the scene id waves is used twice"_s);
        // A test's own origin is allowed when it is listed.
        QJsonObject local = scene();
        local.insert(u"thumbnail"_s, u"http://127.0.0.1:8080/t.jpg"_s);
        QJsonObject copy = rendition(1080);
        copy.insert(u"url"_s, u"http://127.0.0.1:8080/a.webm"_s);
        local.insert(u"renditions"_s, QJsonArray { copy });
        QVERIFY(parseCatalogue(catalogue({ local }), { u"http://127.0.0.1:8080"_s }, &problem));
        QVERIFY(!parseCatalogue(catalogue({ local }), origins, &problem));
    }

    void decodeLimitsAndRates()
    {
        QCOMPARE(decodeLimit(u"vp9"_s, 8), 2160);
        QCOMPARE(decodeLimit(u"h264"_s, 8), 2160);
        QCOMPARE(decodeLimit(u"hevc"_s, 8), 2160);
        QCOMPARE(decodeLimit(u"av1"_s, 8), 1080);
        QCOMPARE(decodeLimit(u"vp8"_s, 8), 1080);
        QCOMPARE(decodeLimit(u"vp9"_s, 10), 1080);
        Rendition copy;
        copy.bytes = 25'000'000;
        QCOMPARE(bitRate(copy, 8), 25e6);
        QCOMPARE(bitRate(copy, 0), 0.0);
    }

    void theCopyFitsTheScreen()
    {
        const Scene waves = sceneOf({ rendition(2160), rendition(1080), rendition(480) });
        QCOMPARE(chooseRendition(waves, { 3840, 2160 })->size.height(), 2160);
        QCOMPARE(chooseRendition(waves, { 1920, 1080 })->size.height(), 1080);
        QCOMPARE(chooseRendition(waves, { })->size.height(), 1080);
        QCOMPARE(chooseRendition(waves, { 1280, 720 })->size.height(), 1080);
        QCOMPARE(chooseRendition(waves, { 640, 360 })->size.height(), 480);
        // A cap from the fallback: the tallest under it.
        QCOMPARE(chooseRendition(waves, { 3840, 2160 }, 2159)->size.height(), 1080);
        QCOMPARE(chooseRendition(waves, { 3840, 2160 }, 1079)->size.height(), 480);
        QVERIFY(!chooseRendition(waves, { 3840, 2160 }, 479));
        // Nothing taller than the screen: the tallest.
        const Scene small = sceneOf({ rendition(480), rendition(720) });
        QCOMPARE(chooseRendition(small, { 3840, 2160 })->size.height(), 720);
    }

    void codecAndRateDecideBetweenCopies()
    {
        // VP9 before H.264, HEVC, AV1 and VP8 at one height; then the smaller file.
        const Scene mixed = sceneOf(
            { rendition(1080, u"vp8"_s), rendition(1080, u"av1"_s), rendition(1080, u"hevc"_s),
                rendition(1080, u"h264"_s, 2e6), rendition(1080, u"h264"_s, 1e6) });
        const Rendition first = *chooseRendition(mixed, { 1920, 1080 });
        QCOMPARE(first.codec, u"h264"_s);
        QCOMPARE(first.bytes, 1'000'000);
        const Scene vp = sceneOf({ rendition(1080, u"vp8"_s), rendition(1080, u"vp9"_s) });
        QCOMPARE(chooseRendition(vp, { 1920, 1080 })->codec, u"vp9"_s);
        // AV1 and VP8 above 1080 lines are left out.
        const Scene software = sceneOf(
            { rendition(2160, u"av1"_s), rendition(2160, u"vp8"_s), rendition(1080, u"vp9"_s) });
        QCOMPARE(chooseRendition(software, { 3840, 2160 })->size.height(), 1080);
        // More than 25 Mbit/s is left out: 160 MB in 40 s is 32 Mbit/s.
        const Scene fast = sceneOf({ rendition(2160, u"vp9"_s, 160e6), rendition(1080) });
        QCOMPARE(chooseRendition(fast, { 3840, 2160 })->size.height(), 1080);
        const Scene none = sceneOf({ rendition(2160, u"av1"_s) });
        QVERIFY(!chooseRendition(none, { 3840, 2160 }));
    }

    void wideFootagePansSlowly()
    {
        // 21:9 footage on a 16:9 view: it fills the height and travels across the extra width.
        const ScenePan pan
            = planScenePan({ 2520, 1080 }, { 1920, 1080 }, { 1920, 1080 }, Motion::Full);
        QCOMPARE(pan.height, 1080.0);
        QCOMPARE(pan.width, 2520.0);
        QCOMPARE(pan.y, 0.0);
        QCOMPARE(pan.fromX, 0.0);
        QCOMPARE(pan.toX, -600.0);
        QVERIFY(pan.moving());
        // 600 px at 1 % of the width (19.2 px) a second: 31.25 s.
        QCOMPARE(pan.sweepMs, 31250);
        // Reduced and none keep it still and centred.
        for (const Motion motion : { Motion::Reduced, Motion::None }) {
            const ScenePan still
                = planScenePan({ 2520, 1080 }, { 1920, 1080 }, { 1920, 1080 }, motion);
            QVERIFY(!still.moving());
            QCOMPARE(still.fromX, -300.0);
            QCOMPARE(still.toX, -300.0);
            QCOMPARE(still.width, 2520.0);
        }
    }

    void footageOfTheScreensShapePansOnlyWhenSharper()
    {
        // 16:9 at the screen's resolution: no room, still.
        ScenePan pan = planScenePan({ 1920, 1080 }, { 1920, 1080 }, { 1920, 1080 }, Motion::Full);
        QVERIFY(!pan.moving());
        QCOMPARE(pan.width, 1920.0);
        QCOMPARE(pan.fromX, 0.0);
        // 4K footage on a 1080p screen: enlarged by at most 1.2, never past its own pixels, and
        // the pan crosses the room that gives. The minimum sweep applies.
        pan = planScenePan({ 3840, 2160 }, { 1920, 1080 }, { 1920, 1080 }, Motion::Full);
        QVERIFY(pan.moving());
        QCOMPARE(pan.width, 1920 * 1.2);
        QCOMPARE(pan.height, 1080 * 1.2);
        QCOMPARE(pan.y, -108.0);
        QCOMPARE(pan.toX, -384.0);
        QCOMPARE(pan.sweepMs, kMinSweepMs);
        // 2160 lines on a 2000-line screen: 8 % larger, enough room.
        pan = planScenePan({ 3840, 2160 }, { 1920, 1080 }, { 3200, 2000 }, Motion::Full);
        QCOMPARE(pan.height, 1080 * 1.08);
        QVERIFY(pan.moving());
        // A sliver of extra lines is too little room.
        pan = planScenePan({ 1928, 1084 }, { 1920, 1080 }, { 1920, 1080 }, Motion::Full);
        QVERIFY(!pan.moving());
        // A view in logical pixels (225 % scale) and an unknown screen.
        pan = planScenePan({ 3840, 2160 }, { 1707, 960 }, { }, Motion::Full);
        QVERIFY(pan.moving());
        // Tall footage covers the width and stays.
        pan = planScenePan({ 1080, 1920 }, { 1920, 1080 }, { 1920, 1080 }, Motion::Full);
        QCOMPARE(pan.width, 1920.0);
        QVERIFY(!pan.moving());
        QVERIFY(pan.y < 0);
        // Without a size: the view.
        pan = planScenePan({ }, { 1920, 1080 }, { }, Motion::Full);
        QCOMPARE(pan.width, 1920.0);
        QCOMPARE(pan.height, 1080.0);
        QVERIFY(!pan.moving());
    }
};

QTEST_GUILESS_MAIN(TestScenery)
#include "test_scenery.moc"
