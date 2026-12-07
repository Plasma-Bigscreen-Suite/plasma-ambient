// min_resolution: the thresholds, either way round, the 2 % allowance, unknown sizes, the screen
// at a device pixel ratio of 2.25, and which copy of a picture is downloaded.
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
        QCOMPARE(renditionFor(item, MinResolution::Any, kTelevision)->url, item.url);
        QCOMPARE(renditionFor(item, MinResolution::Hd, kTelevision)->url, item.url);
        // Only the original is.
        const std::optional<MediaItem> full = renditionFor(item, MinResolution::FourK, kTelevision);
        QVERIFY(full);
        QCOMPARE(full->url, item.fullUrl);
        QCOMPARE(full->size, item.fullSize);
        // Neither is.
        item.fullSize = QSize(4000, 2000);
        QVERIFY(!renditionFor(item, MinResolution::FourK, kTelevision));
        item.fullUrl.clear();
        item.fullSize = QSize(8841, 4415);
        QVERIFY(!renditionFor(item, MinResolution::FourK, kTelevision));
        // An unknown size is downloaded and measured.
        item.size = QSize();
        QCOMPARE(renditionFor(item, MinResolution::FourK, kTelevision)->key, item.key);
        // Videos are not judged.
        MediaItem video;
        video.kind = u"video"_s;
        video.size = QSize(640, 360);
        QVERIFY(renditionFor(video, MinResolution::FourK, kTelevision));
    }
};

QTEST_GUILESS_MAIN(TestResolution)
#include "test_resolution.moc"
