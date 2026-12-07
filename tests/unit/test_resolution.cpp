// min_resolution and picture_shape: the thresholds, either way round, the 2 % allowance, unknown
// sizes, the screen at a device pixel ratio of 2.25, panoramas with each quality, and which copy
// of a picture is downloaded.
#include "resolution.h"

#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

// A 4K television at 225 %: 1707x960 logical pixels.
const QSize kTelevision = physicalPixels(QSize(1707, 960), 2.25);

} // namespace

class TestResolution : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void parsesTheValues()
    {
        QCOMPARE(parseMinResolution(u"any"_s), MinResolution::Any);
        QCOMPARE(parseMinResolution(u"hd"_s), MinResolution::Hd);
        QCOMPARE(parseMinResolution(u"4k"_s), MinResolution::FourK);
        QCOMPARE(parseMinResolution(u"screen"_s), MinResolution::Screen);
        QCOMPARE(parseMinResolution(u"8k"_s), MinResolution::Any);
        QCOMPARE(parsePictureShape(u"panorama"_s), PictureShape::Panorama);
        QCOMPARE(parsePictureShape(u"any"_s), PictureShape::Any);
        QCOMPARE(parsePictureShape(u"wide"_s), PictureShape::Any);
    }

    void thresholds_data()
    {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<int>("option");
        QTest::addColumn<int>("fit");
        const int any = int(MinResolution::Any);
        const int hd = int(MinResolution::Hd);
        const int uhd = int(MinResolution::FourK);
        const int yes = int(Fit::Yes);
        const int no = int(Fit::No);
        const int unknown = int(Fit::Unknown);
        QTest::newRow("any takes a thumbnail") << QSize(64, 36) << any << yes;
        QTest::newRow("any takes the unknown") << QSize() << any << yes;
        QTest::newRow("hd 1920x1080") << QSize(1920, 1080) << hd << yes;
        QTest::newRow("hd portrait 1080x1920") << QSize(1080, 1920) << hd << yes;
        QTest::newRow("hd 1882x1059, inside 2 %") << QSize(1882, 1059) << hd << yes;
        QTest::newRow("hd 1881x1080, short by 2.03 %") << QSize(1881, 1080) << hd << no;
        QTest::newRow("hd 1920x1058, short by 2.04 %") << QSize(1920, 1058) << hd << no;
        QTest::newRow("hd 1440x960 (an Immich preview)") << QSize(1440, 960) << hd << no;
        QTest::newRow("hd 4000x900 panorama") << QSize(4000, 900) << hd << no;
        QTest::newRow("hd unknown") << QSize() << hd << unknown;
        QTest::newRow("hd 0x1080") << QSize(0, 1080) << hd << unknown;
        QTest::newRow("4k 3840x2160") << QSize(3840, 2160) << uhd << yes;
        QTest::newRow("4k portrait 2160x3840") << QSize(2160, 3840) << uhd << yes;
        QTest::newRow("4k 3840x2140, a few rows cropped") << QSize(3840, 2140) << uhd << yes;
        QTest::newRow("4k 3764x2117, the edge of 2 %") << QSize(3764, 2117) << uhd << yes;
        QTest::newRow("4k 3763x2160") << QSize(3763, 2160) << uhd << no;
        QTest::newRow("4k 3840x2116") << QSize(3840, 2116) << uhd << no;
        QTest::newRow("4k 4000x1800 panorama") << QSize(4000, 1800) << uhd << no;
        QTest::newRow("4k 3840x1918 (a Commons copy of a 2:1 picture)")
            << QSize(3840, 1918) << uhd << no;
        QTest::newRow("4k 4032x3024 (a phone's 12 MP)") << QSize(4032, 3024) << uhd << yes;
        QTest::newRow("4k 1920x1080") << QSize(1920, 1080) << uhd << no;
        QTest::newRow("4k unknown") << QSize() << uhd << unknown;
    }

    void thresholds()
    {
        QFETCH(QSize, size);
        QFETCH(int, option);
        QFETCH(int, fit);
        QCOMPARE(int(fitsResolution(size, MinResolution(option), kTelevision)), fit);
    }

    void physicalPixelsUndoTheRounding_data()
    {
        QTest::addColumn<QSize>("logical");
        QTest::addColumn<double>("ratio");
        QTest::addColumn<QSize>("physical");
        QTest::newRow("4K at 225 %") << QSize(1707, 960) << 2.25 << QSize(3840, 2160);
        QTest::newRow("4K at 200 %") << QSize(1920, 1080) << 2.0 << QSize(3840, 2160);
        QTest::newRow("4K at 150 %") << QSize(2560, 1440) << 1.5 << QSize(3840, 2160);
        QTest::newRow("1080p at 175 %") << QSize(1097, 617) << 1.75 << QSize(1920, 1080);
        QTest::newRow("1366x768 at 100 %") << QSize(1366, 768) << 1.0 << QSize(1366, 768);
        QTest::newRow("portrait 4K at 225 %") << QSize(960, 1707) << 2.25 << QSize(2160, 3840);
        QTest::newRow("nothing") << QSize() << 2.25 << QSize();
    }

    void physicalPixelsUndoTheRounding()
    {
        QFETCH(QSize, logical);
        QFETCH(double, ratio);
        QFETCH(QSize, physical);
        QCOMPARE(physicalPixels(logical, ratio), physical);
    }

    void screenAtTwoPointTwoFive()
    {
        QCOMPARE(kTelevision, QSize(3840, 2160));
        const auto fits = [](QSize size, QSize screen) {
            return fitsResolution(size, MinResolution::Screen, screen);
        };
        QCOMPARE(fits(QSize(3840, 2160), kTelevision), Fit::Yes);
        QCOMPARE(fits(QSize(6000, 4000), kTelevision), Fit::Yes);
        QCOMPARE(fits(QSize(3840, 2120), kTelevision), Fit::Yes);
        QCOMPARE(fits(QSize(3840, 2000), kTelevision), Fit::No);
        // Compared as the screen stands: a portrait 4K picture does not fill a landscape screen.
        QCOMPARE(fits(QSize(2160, 3840), kTelevision), Fit::No);
        QCOMPARE(fits(QSize(2160, 3840), QSize(2160, 3840)), Fit::Yes);
        QCOMPARE(fits(QSize(1920, 1080), kTelevision), Fit::No);
        QCOMPARE(fits(QSize(1920, 1080), QSize(1920, 1080)), Fit::Yes);
        QCOMPARE(fits(QSize(), kTelevision), Fit::Unknown);
        // Not known yet: as a 1080p screen.
        QCOMPARE(fits(QSize(1920, 1080), QSize()), Fit::Yes);
        QCOMPARE(fits(QSize(1600, 900), QSize()), Fit::No);
    }

    void renditionPicksTheCopyThatIsGoodEnough()
    {
        MediaItem item;
        item.key = u"commons-1"_s;
        item.url = QUrl(u"https://example.org/thumb/3840px-a.jpg"_s);
        item.size = QSize(3840, 1918);
        item.fullUrl = QUrl(u"https://example.org/a.jpg"_s);
        item.fullSize = QSize(8841, 4415);
        // Good enough as it is.
        QCOMPARE(renditionFor(item, { MinResolution::Any, PictureShape::Any, kTelevision })->url,
            item.url);
        QCOMPARE(renditionFor(item, { MinResolution::Hd, PictureShape::Any, kTelevision })->url,
            item.url);
        // Only the original is.
        const std::optional<MediaItem> full
            = renditionFor(item, { MinResolution::FourK, PictureShape::Any, kTelevision });
        QVERIFY(full);
        QCOMPARE(full->url, item.fullUrl);
        QCOMPARE(full->size, item.fullSize);
        // Neither is.
        item.fullSize = QSize(4000, 2000);
        QVERIFY(!renditionFor(item, { MinResolution::FourK, PictureShape::Any, kTelevision }));
        item.fullUrl.clear();
        item.fullSize = QSize(8841, 4415);
        QVERIFY(!renditionFor(item, { MinResolution::FourK, PictureShape::Any, kTelevision }));
        // An unknown size is downloaded and measured.
        item.size = QSize();
        QCOMPARE(renditionFor(item, { MinResolution::FourK, PictureShape::Any, kTelevision })->key,
            item.key);
        // Videos are not judged.
        MediaItem video;
        video.kind = u"video"_s;
        video.size = QSize(640, 360);
        QVERIFY(renditionFor(video, { MinResolution::FourK, PictureShape::Panorama, kTelevision }));
    }

    void panoramasWithEachQuality_data()
    {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<int>("resolution");
        QTest::addColumn<int>("verdict");
        const auto row = [](const char *name, QSize size, MinResolution resolution, Verdict v) {
            QTest::newRow(name) << size << int(resolution) << int(v);
        };
        // A panorama fills the screen's height: its height decides whether it is sharp.
        row("11000x2160 4k", { 11000, 2160 }, MinResolution::FourK, Verdict::Eligible);
        row("11000x2160 screen", { 11000, 2160 }, MinResolution::Screen, Verdict::Eligible);
        row("8000x2000 4k", { 8000, 2000 }, MinResolution::FourK, Verdict::TooSmall);
        row("8000x2000 screen", { 8000, 2000 }, MinResolution::Screen, Verdict::TooSmall);
        row("8000x2000 hd", { 8000, 2000 }, MinResolution::Hd, Verdict::Eligible);
        row("8000x2000 any", { 8000, 2000 }, MinResolution::Any, Verdict::Eligible);
        row("12000x2120 4k (allowance)", { 12000, 2120 }, MinResolution::FourK, Verdict::Eligible);
        row("6000x1000 hd", { 6000, 1000 }, MinResolution::Hd, Verdict::TooSmall);
        // 2.22:1 is no panorama on a 16:9 screen, however large.
        row("4000x1800 any", { 4000, 1800 }, MinResolution::Any, Verdict::NotPanorama);
        row("4000x1800 4k", { 4000, 1800 }, MinResolution::FourK, Verdict::NotPanorama);
        row("8000x6000 4k", { 8000, 6000 }, MinResolution::FourK, Verdict::NotPanorama);
        // Tall pictures are not panoramas.
        row("2160x11000 4k", { 2160, 11000 }, MinResolution::FourK, Verdict::NotPanorama);
        row("2160x11000 any", { 2160, 11000 }, MinResolution::Any, Verdict::NotPanorama);
        row("unknown", { }, MinResolution::Any, Verdict::UnknownSize);
    }

    void panoramasWithEachQuality()
    {
        QFETCH(QSize, size);
        QFETCH(int, resolution);
        QFETCH(int, verdict);
        const PictureFilter filter { MinResolution(resolution), PictureShape::Panorama,
            kTelevision };
        QCOMPARE(int(judge(size, filter)), verdict);
    }

    void judgeWithoutPanoramas()
    {
        const PictureFilter any;
        QCOMPARE(judge(QSize(), any), Verdict::Eligible); // nothing is asked: nothing to know
        QCOMPARE(judge(QSize(640, 480), any), Verdict::Eligible);
        const PictureFilter uhd { MinResolution::FourK, PictureShape::Any, kTelevision };
        QCOMPARE(judge(QSize(), uhd), Verdict::UnknownSize);
        QCOMPARE(judge(QSize(4000, 1800), uhd), Verdict::TooSmall);
        QCOMPARE(judge(QSize(2160, 3840), uhd), Verdict::Eligible);
        // Not known yet: the screen is 1080p, 16:9.
        const PictureFilter wide { MinResolution::Any, PictureShape::Panorama, QSize() };
        QCOMPARE(judge(QSize(3000, 1000), wide), Verdict::Eligible);
        QCOMPARE(judge(QSize(2900, 1000), wide), Verdict::NotPanorama);
    }

    // A panorama comes at a copy at least as tall as the screen: the 3840 wide copy of a 4:1
    // panorama is 960 pixels tall.
    void panoramaRenditionByHeight()
    {
        MediaItem item;
        item.key = u"commons-2"_s;
        item.url = QUrl(u"https://example.org/thumb/3840px-p.jpg"_s);
        item.size = QSize(3840, 960);
        item.fullUrl = QUrl(u"https://example.org/p.jpg"_s);
        item.fullSize = QSize(12000, 3000);
        const auto pick = [&item](MinResolution resolution, QSize screen = kTelevision) {
            return renditionFor(item, { resolution, PictureShape::Panorama, screen });
        };
        for (const MinResolution resolution : { MinResolution::Any, MinResolution::Hd,
                 MinResolution::FourK, MinResolution::Screen }) {
            QCOMPARE(pick(resolution)->url, item.fullUrl);
            QCOMPARE(pick(resolution)->size, item.fullSize);
        }
        // On a 720p screen the 960 pixel copy is tall enough.
        QCOMPARE(pick(MinResolution::Any, QSize(1280, 720))->url, item.url);
        // Without panoramas only the copy only has to be as sharp as asked.
        QCOMPARE(renditionFor(item, { MinResolution::Any, PictureShape::Any, kTelevision })->url,
            item.url);
        // The original is too large to download: the copy, unless the quality excludes it.
        item.fullUrl.clear();
        QCOMPARE(pick(MinResolution::Any)->url, item.url);
        QVERIFY(!pick(MinResolution::Hd));
        // A small panorama: the taller copy, when the quality allows it.
        item.fullUrl = QUrl(u"https://example.org/p.jpg"_s);
        item.fullSize = QSize(6000, 1500);
        QCOMPARE(pick(MinResolution::Any)->url, item.fullUrl);
        QVERIFY(!pick(MinResolution::FourK));
        item.fullSize = QSize(3000, 750); // not taller: the copy
        QCOMPARE(pick(MinResolution::Any)->url, item.url);
        // A thumbnail tall enough already.
        item.size = QSize(9000, 2250);
        item.fullSize = QSize(18000, 4500);
        QCOMPARE(pick(MinResolution::FourK)->url, item.url);
        // Not a panorama, or the shape not known: never downloaded.
        item.size = QSize(3840, 2560);
        item.fullSize = QSize(6000, 4000);
        QVERIFY(!pick(MinResolution::Any));
        item.size = QSize();
        item.fullSize = QSize();
        QVERIFY(!pick(MinResolution::Any));
        // Only the original's size is known: it decides the shape.
        item.fullSize = QSize(12000, 3000);
        QCOMPARE(pick(MinResolution::FourK)->url, item.fullUrl);
    }
};

QTEST_GUILESS_MAIN(TestResolution)
#include "test_resolution.moc"
