#include "controller.h"
#include "fakeclock.h"
#include "fakeimmich.h"
#include "fakescenic.h"
#include "httpclient.h"
#include "immich.h"
#include "immichclient.h"
#include "mediacache.h"
#include "scenicclient.h"
#include "settingsstore.h"
#include "sizedpicture.h"
#include "slideshow.h"
#include "testrandom.h"
#include "viewbridge.h"

#include <QFile>
#include <QImageReader>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;
using fake::FakeImmich;

namespace {

struct Fixture {
    explicit Fixture(const Endpoints &endpoints = Endpoints { })
        : scenic(
              http, endpoints.commons.host() == u"commons.wikimedia.org"_s ? offline() : endpoints)
    {
    }

    static Endpoints offline()
    {
        Endpoints endpoints;
        endpoints.commons = QUrl(u"http://127.0.0.1:9/w/api.php"_s);
        endpoints.nasa = QUrl(u"http://127.0.0.1:9/nasa"_s);
        endpoints.downloadOrigins = { u"http://127.0.0.1:9"_s };
        return endpoints;
    }

    void cacheItem(const QString &key, const QString &collection = u"mountains"_s)
    {
        QVERIFY(cache.prepare());
        QFile file(cache.filePath(key));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(fake::FakeScenic::picture());
        file.close();
        MediaItem item;
        item.key = key;
        item.title = key;
        item.attribution = u"someone"_s;
        QJsonObject details = item.details();
        details.insert(u"collection"_s, collection);
        cache.add(key, details);
    }

    // A cached picture whose file is `size` pixels (a header only), not yet measured: as an older
    // version left it. A video when `video`; an unreadable file when `size` is empty.
    void cacheSized(const QString &key, QSize size, bool video = false)
    {
        QVERIFY(cache.prepare());
        QFile file(cache.filePath(key));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(size.isEmpty() ? QByteArray("not a picture") : fake::sizedPicture(size));
        file.close();
        MediaItem item;
        item.key = key;
        item.size = QSize(9000, 6000); // what a source said; the file decides
        if (video)
            item.kind = u"video"_s;
        QJsonObject details = item.details();
        details.insert(u"collection"_s, u"mountains"_s);
        cache.add(key, details);
    }

    QJsonObject pictures() const { return controller.getState().value(u"pictures"_s).toObject(); }

    // Steps through the slideshow until the source has nothing more to download.
    void drain(int steps = 12)
    {
        for (int i = 0; i < steps; ++i) {
            QTRY_VERIFY(!slideshow.busy());
            slideshow.next();
        }
        QTRY_VERIFY(!slideshow.busy());
    }

    // A cached Immich item found under `identity`.
    void cacheImmichItem(const QString &id, const QByteArray &identity)
    {
        QVERIFY(cache.prepare());
        const QString key = u"immich-"_s + id;
        QFile file(cache.filePath(key));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(fake::FakeScenic::picture());
        file.close();
        MediaItem item;
        item.key = key;
        item.sourceId = id;
        QJsonObject details = item.details();
        details.insert(u"filter"_s, QString::fromLatin1(identity));
        cache.add(key, details);
    }

    // Immich as the source, on `server`, with these settings on top.
    void useImmich(const QUrl &server, QJsonObject arguments = { })
    {
        immich.setServer(server, u"secret-key-123"_s);
        arguments.insert(u"source"_s, u"immich"_s);
        configure(arguments);
        slideshow.setImmichServer(server);
    }

    QByteArray identity(const QUrl &server) const
    {
        return filterHash(server, filtersFrom(slideshowSettings));
    }

    void configure(const QJsonObject &arguments)
    {
        const ConfigureResult result
            = ambient::configure(slideshowSettings, arguments, collectionIds());
        QVERIFY(result.ok);
        slideshowSettings = result.settings;
        slideshow.setSettings(slideshowSettings);
    }

    QTemporaryDir temp;
    SettingsStore store { temp.filePath(u"config"_s) };
    Controller controller { store, u"1.0.0"_s };
    fake::FakeClock clock;
    ViewBridge bridge { clock, ambient::test::fixed(0.5) };
    MediaCache cache { temp.filePath(u"cache"_s), clock };
    HttpClient http;
    ScenicClient scenic;
    ImmichClient immich { http, ambient::test::seeded(3) };
    Slideshow slideshow { cache, scenic, immich, bridge, controller, clock,
        ambient::test::seeded(7) };
    Settings slideshowSettings;
    QMetaObject::Connection counts = QObject::connect(&slideshow, &Slideshow::countsChanged,
        &controller, [this] { controller.setPictureCounts(slideshow.counts()); });
};

} // namespace

class TestSlideshow : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void showsCachedItemsWithNoNetwork()
    {
        Fixture f;
        f.cacheItem(u"commons-1"_s);
        f.cacheItem(u"commons-2"_s);
        f.slideshow.setActive(true);
        QVERIFY(f.bridge.hasPicture());
        QVERIFY(f.slideshow.currentKey().startsWith(u"commons-"_s));
        QCOMPARE(f.controller.getState().value(u"current"_s).toObject().value(u"title"_s),
            f.slideshow.currentKey());
        QTRY_VERIFY(!f.slideshow.busy());
        QCOMPARE(f.slideshow.retryAtMs(), f.clock.monotonic + 30000);
        QVERIFY(f.bridge.hasPicture());
    }

    void clearCacheKeepsOnlyWhatIsOnScreen()
    {
        Fixture f;
        f.cacheItem(u"commons-1"_s);
        f.cacheItem(u"commons-2"_s);
        f.cacheItem(u"commons-3"_s);
        f.slideshow.clearCache();
        QCOMPARE(f.cache.keys().size(), 0);
        QCOMPARE(f.cache.totalBytes(), 0);
        QVERIFY(f.slideshow.playlistItems().isEmpty());
        f.cacheItem(u"commons-4"_s);
        f.cacheItem(u"commons-5"_s);
        f.slideshow.setActive(true);
        const QString shown = f.slideshow.currentKey();
        QVERIFY(!shown.isEmpty());
        f.slideshow.clearCache();
        QCOMPARE(f.cache.keys(), QStringList { shown });
        QVERIFY(QFile::exists(f.cache.filePath(shown)));
    }

    void fallbackWhenCacheEmptyAndOffline()
    {
        Fixture f;
        QSignalSpy slides(&f.bridge, &ViewBridge::slideChanged);
        f.slideshow.setActive(true);
        QVERIFY(!f.bridge.hasPicture());
        QCOMPARE(slides.size(), 1);
        QVERIFY(f.controller.getState().value(u"current"_s).isNull());
        f.slideshow.next();
        QCOMPARE(slides.size(), 1); // the gradient keeps going
        QVERIFY(f.slideshow.currentKey().isEmpty());
    }

    void advancesOnInterval()
    {
        Fixture f;
        f.configure({ { u"interval"_s, 5 } });
        QCOMPARE(f.slideshow.intervalMs(), 5000);
        f.cacheItem(u"commons-1"_s);
        f.slideshow.setActive(true);
        QVERIFY(!f.slideshow.timerActive());
        f.slideshow.setExposed(true);
        QVERIFY(f.slideshow.timerActive());
        f.slideshow.setActive(true);
        f.slideshow.setActive(false);
        QVERIFY(!f.slideshow.timerActive());
        QVERIFY(f.slideshow.currentKey().isEmpty());
    }

    void nextAdvancesNow()
    {
        Fixture f;
        f.cacheItem(u"commons-1"_s);
        f.cacheItem(u"commons-2"_s);
        f.slideshow.setActive(true);
        const int before = f.bridge.slide();
        const QString first = f.slideshow.currentKey();
        f.slideshow.next();
        QCOMPARE(f.bridge.slide(), before + 1);
        QVERIFY(f.slideshow.currentKey() != first);
        f.slideshow.setActive(false);
        f.slideshow.next();
        QCOMPARE(f.bridge.slide(), before + 1);
    }

    void prefetchesExactlyOneAhead()
    {
        fake::FakeScenic fake;
        Fixture f(fake.endpoints());
        f.slideshow.setActive(true);
        // Nothing cached: the gradient, one page, one download, and the picture right away.
        QTRY_VERIFY(f.bridge.hasPicture());
        QTRY_VERIFY(!f.slideshow.busy());
        QCOMPARE(fake.server.count("/w/api.php"), 1);
        // The first download is shown at once, and one more is fetched ahead of it.
        QCOMPARE(fake.server.requests.size() - 1, 2);
        QCOMPARE(f.cache.keys().size(), 2);
        const int waiting = f.slideshow.candidates();
        QVERIFY(waiting > 0);
        f.slideshow.next();
        QTRY_VERIFY(!f.slideshow.busy());
        QCOMPARE(fake.server.requests.size() - 1, 3);
        QCOMPARE(f.slideshow.candidates(), waiting - 1);
        QCOMPARE(f.cache.keys().size(), 3);
        QCOMPARE(
            f.cache.details(f.cache.keys().first()).value(u"collection"_s).toString(), u"all"_s);
    }

    void repliesForAnOldCollectionAreDropped()
    {
        fake::FakeScenic fake;
        Fixture f(fake.endpoints());
        f.slideshow.setActive(true); // asks for a page of "all"
        f.configure({ { u"collection"_s, u"cities"_s } }); // and asks again for "cities"
        QTRY_VERIFY(f.bridge.hasPicture());
        QTRY_VERIFY(!f.slideshow.busy());
        for (const QString &key : f.cache.keys())
            QCOMPARE(f.cache.details(key).value(u"collection"_s).toString(), u"cities"_s);
    }

    void downloadsForAnOldCollectionAreDropped()
    {
        fake::FakeScenic fake;
        fake.downloadDelayMs = 400;
        Fixture f(fake.endpoints());
        f.slideshow.setActive(true);
        // The page has come back and the download is under way.
        QTRY_VERIFY(f.slideshow.busy() && f.slideshow.candidates() > 0);
        f.configure({ { u"collection"_s, u"cities"_s } });
        QTest::qWait(600);
        for (const QString &key : f.cache.keys())
            QCOMPARE(f.cache.details(key).value(u"collection"_s).toString(), u"cities"_s);
    }

    void failedDownloadIsSkippedWithoutBlankFrame()
    {
        fake::FakeScenic fake;
        fake.failDownloads = true;
        Fixture f(fake.endpoints());
        f.cacheItem(u"commons-1"_s);
        f.slideshow.setActive(true);
        QVERIFY(f.bridge.hasPicture());
        QTRY_VERIFY(f.slideshow.retryAtMs() > 0);
        QVERIFY(f.bridge.hasPicture());
        QCOMPARE(f.cache.keys(), QStringList { u"commons-1"_s });
    }

    void backoffAfterFailures()
    {
        fake::FakeScenic fake;
        fake.commons = fake::FakeScenic::Commons::Fail;
        Fixture f(fake.endpoints());
        f.slideshow.setActive(true);
        QTRY_COMPARE(f.slideshow.retryAtMs(), f.clock.monotonic + 30000);
        f.slideshow.next();
        QCOMPARE(fake.server.requests.size(), 1); // still waiting
        f.clock.advance(30000);
        f.slideshow.next();
        QTRY_COMPARE(f.slideshow.retryAtMs(), f.clock.monotonic + 120000);
        f.clock.advance(120000);
        f.slideshow.next();
        QTRY_COMPARE(f.slideshow.retryAtMs(), f.clock.monotonic + 600000);
        f.clock.advance(600000);
        f.slideshow.next();
        QTRY_COMPARE(f.slideshow.retryAtMs(), f.clock.monotonic + 600000);
        QCOMPARE(fake.server.requests.size(), 4);
        // A success resets the wait.
        fake.commons = fake::FakeScenic::Commons::Fixture;
        f.clock.advance(600000);
        f.slideshow.next();
        QTRY_VERIFY(f.bridge.hasPicture());
        QCOMPARE(f.slideshow.retryAtMs(), 0);
    }

    void collectionChangeRebuildsThePlaylist()
    {
        Fixture f;
        f.cacheItem(u"commons-m"_s, u"mountains"_s);
        f.cacheItem(u"commons-c"_s, u"cities"_s);
        f.cacheItem(u"immich-x"_s, u"all"_s);
        f.slideshow.setActive(true);
        QCOMPARE(f.slideshow.playlistItems().size(), 2);
        f.configure({ { u"collection"_s, u"cities"_s } });
        QCOMPARE(f.slideshow.playlistItems(), QStringList { u"commons-c"_s });
        QCOMPARE(f.slideshow.currentKey(), u"commons-c"_s);
        f.configure({ { u"interval"_s, 10 } });
        QCOMPARE(f.slideshow.playlistItems(), QStringList { u"commons-c"_s });
    }

    void collectionChangeWhileIdleShowsNothing()
    {
        Fixture f;
        f.cacheItem(u"commons-m"_s, u"mountains"_s);
        f.configure({ { u"collection"_s, u"mountains"_s } });
        QCOMPARE(f.bridge.slide(), 0);
    }

    void pausedWhileNotExposed()
    {
        Fixture f;
        f.slideshow.setActive(true);
        f.slideshow.setExposed(true);
        QVERIFY(f.slideshow.timerActive());
        f.slideshow.setExposed(false);
        QVERIFY(!f.slideshow.timerActive());
    }

    void pictureFailureDropsTheItem()
    {
        Fixture f;
        f.cacheItem(u"commons-1"_s);
        f.cacheItem(u"commons-2"_s);
        f.slideshow.setActive(true);
        const QString broken = f.slideshow.currentKey();
        QTest::ignoreMessage(QtInfoMsg, QRegularExpression(u"could not show"_s));
        f.slideshow.pictureFailed();
        QVERIFY(!f.cache.contains(broken));
        QVERIFY(f.slideshow.currentKey() != broken);
        QVERIFY(!f.slideshow.currentKey().isEmpty());
        f.slideshow.setActive(false);
        f.slideshow.pictureFailed();
        QCOMPARE(f.cache.keys().size(), 1);
    }

    void unwritableCacheBacksOff()
    {
        fake::FakeScenic fake;
        Fixture f(fake.endpoints());
        QFile blocker(f.temp.filePath(u"cache"_s));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"cache directory"_s));
        f.slideshow.setVideoSupported(false);
        f.slideshow.setActive(true);
        QTRY_VERIFY(f.slideshow.retryAtMs() > 0);
        QVERIFY(!f.bridge.hasPicture());
    }

    void immichDownloadsWithFaces()
    {
        FakeImmich server;
        server.assets = { { FakeImmich::uuid(1) } };
        Fixture f;
        f.useImmich(server.base());
        f.slideshow.setActive(true);
        QTRY_VERIFY(f.bridge.hasPicture());
        const QString key = u"immich-"_s + FakeImmich::uuid(1);
        QCOMPARE(f.slideshow.currentKey(), key);
        const QJsonObject details = f.cache.details(key);
        QCOMPARE(
            details.value(u"filter"_s).toString(), QString::fromLatin1(f.identity(server.base())));
        QCOMPARE(MediaItem::fromDetails(key, details).faces.size(), 1);
        QVERIFY(!details.contains(u"collection"_s));
    }

    void immichFilterChangeDropsOldEntries()
    {
        FakeImmich server;
        server.dropped.insert(u"/api/server/version"_s);
        Fixture f;
        f.useImmich(server.base(), { { u"people"_s, QJsonArray { FakeImmich::uuid(0x101) } } });
        const QByteArray current = f.identity(server.base());
        f.cacheImmichItem(FakeImmich::uuid(1), current);
        f.cacheImmichItem(FakeImmich::uuid(2), "another-filter");
        f.cacheItem(u"commons-1"_s);
        f.slideshow.setActive(true);
        QCOMPARE(f.slideshow.playlistItems(), QStringList { u"immich-"_s + FakeImmich::uuid(1) });
        // Other people: the items found for the old ones leave the cache, except what shows.
        f.configure({ { u"people"_s, QJsonArray { FakeImmich::uuid(0x102) } } });
        QVERIFY(!f.cache.contains(u"immich-"_s + FakeImmich::uuid(2)));
        QVERIFY(f.cache.contains(u"commons-1"_s));
        QVERIFY(f.slideshow.playlistItems().isEmpty());
        f.slideshow.setActive(false);
        f.configure({ { u"people"_s, QJsonArray { FakeImmich::uuid(0x103) } } });
        QVERIFY(f.cache.keys(u"immich-"_s).isEmpty());
        // Scenic again: its items show; Immich settings no longer restart anything.
        f.configure({ { u"source"_s, u"scenic"_s } });
        QCOMPARE(f.slideshow.playlistItems(), QStringList { u"commons-1"_s });
        f.configure({ { u"favorites"_s, true } });
        QCOMPARE(f.slideshow.playlistItems(), QStringList { u"commons-1"_s });
    }

    void removingKeyPurgesImmichCache()
    {
        FakeImmich server;
        server.dropped.insert(u"/api/server/version"_s);
        Fixture f;
        f.useImmich(server.base());
        f.cacheImmichItem(FakeImmich::uuid(1), f.identity(server.base()));
        f.cacheItem(u"commons-1"_s);
        f.slideshow.setImmichServer(server.base()); // unchanged: nothing happens
        QVERIFY(f.cache.contains(u"immich-"_s + FakeImmich::uuid(1)));
        f.immich.setServer(QUrl(), QString());
        f.slideshow.setImmichServer(QUrl());
        QVERIFY(f.cache.keys(u"immich-"_s).isEmpty());
        QVERIFY(f.cache.contains(u"commons-1"_s));
        // Not set up: nothing is asked, the gradient shows.
        f.slideshow.setActive(true);
        QVERIFY(!f.bridge.hasPicture());
        QVERIFY(!f.slideshow.busy());
        QCOMPARE(f.slideshow.retryAtMs(), 0);
    }

    void immichOfflinePlaysCache()
    {
        FakeImmich server;
        server.serverDown = true;
        Fixture f;
        f.useImmich(server.base());
        f.cacheImmichItem(FakeImmich::uuid(1), f.identity(server.base()));
        f.slideshow.setActive(true);
        QVERIFY(f.bridge.hasPicture());
        QTRY_VERIFY(f.slideshow.retryAtMs() > 0);
        QVERIFY(f.bridge.hasPicture());
        QCOMPARE(f.slideshow.currentKey(), u"immich-"_s + FakeImmich::uuid(1));
    }

    void immichVideosSkippedWithoutVideoSupport()
    {
        FakeImmich server;
        server.assets = { { FakeImmich::uuid(4), u"VIDEO"_s } };
        Fixture f;
        f.slideshow.setVideoSupported(false);
        f.useImmich(server.base(), { { u"media"_s, u"both"_s } });
        f.slideshow.setActive(true);
        QTRY_COMPARE(server.searches().size(), 1);
        QTRY_VERIFY(!f.slideshow.busy());
        QCOMPARE(
            server.server.count("/api/assets/" + FakeImmich::uuid(4).toUtf8() + "/video/playback"),
            0);
        QVERIFY(!f.bridge.hasPicture());
    }

    void immichFailedDownloadBacksOff()
    {
        FakeImmich server;
        server.assets = { { FakeImmich::uuid(1) } };
        server.permissions.remove(u"asset.view"_s);
        Fixture f;
        f.useImmich(server.base());
        f.slideshow.setActive(true);
        QTRY_VERIFY(f.slideshow.retryAtMs() > 0);
        QVERIFY(f.cache.keys().isEmpty());
    }

    void immichAnswersForAnOldSourceAreDropped_data()
    {
        QTest::addColumn<QString>("slow");
        QTest::newRow("search") << u"/api/search/random"_s;
        QTest::newRow("faces") << u"/api/faces"_s;
        QTest::newRow("download") << u"/api/assets/"_s + FakeImmich::uuid(1) + u"/thumbnail"_s;
    }

    void immichAnswersForAnOldSourceAreDropped()
    {
        QFETCH(QString, slow);
        FakeImmich server;
        server.assets = { { FakeImmich::uuid(1) } };
        server.delays.insert(slow, 300);
        Fixture f;
        f.useImmich(server.base());
        f.slideshow.setActive(true);
        QTRY_COMPARE(server.server.count(slow.toUtf8()), 1);
        f.configure({ { u"source"_s, u"scenic"_s } });
        QTest::qWait(500);
        QVERIFY(f.cache.keys(u"immich-"_s).isEmpty());
    }

    // The Commons fixture's four pictures: 3840 wide copies of 3840x1918, 3840x1941, 3840x2550
    // and 3840x2510; originals of 8841x4415 (22 MB), 13206x6676 (53 MB: too large), 4288x2848
    // and 4032x2636.
    void scenicPicturesFollowTheQuality_data()
    {
        QTest::addColumn<QString>("option");
        QTest::addColumn<QSize>("screen");
        QTest::addColumn<QStringList>("cached");
        QTest::addColumn<QStringList>("originals");
        const QStringList all { u"commons-22046362"_s, u"commons-22068720"_s, u"commons-27597836"_s,
            u"commons-28822769"_s };
        QTest::newRow("any") << u"any"_s << QSize(3841, 2160) << all << QStringList();
        QTest::newRow("hd") << u"hd"_s << QSize(3841, 2160) << all << QStringList();
        // The 2:1 picture comes as its original; the 53 MB one not at all.
        const QStringList fourK { u"commons-22046362"_s, u"commons-27597836"_s,
            u"commons-28822769"_s };
        QTest::newRow("4k") << u"4k"_s << QSize(3841, 2160) << fourK
                            << QStringList { u"commons-22046362"_s };
        QTest::newRow("screen at 225 %")
            << u"screen"_s << QSize(3841, 2160) << fourK << QStringList { u"commons-22046362"_s };
        QTest::newRow("screen, 1080p") << u"screen"_s << QSize(1920, 1080) << all << QStringList();
    }

    void scenicPicturesFollowTheQuality()
    {
        QFETCH(QString, option);
        QFETCH(QSize, screen);
        QFETCH(QStringList, cached);
        QFETCH(QStringList, originals);
        fake::FakeScenic fake;
        fake.sizedDownloads = true;
        fake.commons = fake::FakeScenic::Commons::Fixture;
        Fixture f(fake.endpoints());
        f.configure({ { u"collection"_s, u"mountains"_s }, { u"min_resolution"_s, option } });
        f.slideshow.setScreenPixels(screen);
        f.slideshow.setActive(true);
        f.drain();
        QStringList keys = f.cache.keys(u"commons-"_s);
        QCOMPARE(keys, cached);
        int fromOriginals = 0;
        for (const QString &key : std::as_const(keys)) {
            // Every file was measured, and it is what it was said to be.
            const MediaItem item = MediaItem::fromDetails(key, f.cache.details(key));
            QVERIFY(item.measured);
            QCOMPARE(item.size, QImageReader(f.cache.filePath(key)).size());
            const bool original = item.size.width() > 3840;
            QCOMPARE(original, originals.contains(key));
            fromOriginals += original ? 1 : 0;
        }
        QCOMPARE(fromOriginals, originals.size());
        // Everything cached (NASA's too) is good enough, so it all plays.
        const qsizetype total = f.cache.keys().size();
        QCOMPARE(f.pictures().value(u"total"_s).toInt(), total);
        QCOMPARE(f.pictures().value(u"eligible"_s).toInt(), total);
        QCOMPARE(f.pictures().value(u"showing_all"_s).toBool(), false);
        QCOMPARE(f.slideshow.playlistItems().size(), total);
    }

    void tooFewGoodPicturesShowAll()
    {
        Fixture f;
        f.configure({ { u"collection"_s, u"mountains"_s }, { u"min_resolution"_s, u"4k"_s } });
        f.slideshow.setScreenPixels(QSize(3841, 2160));
        f.cacheSized(u"commons-1"_s, QSize(1920, 1080));
        f.cacheSized(u"commons-2"_s, QSize(1440, 960));
        f.cacheSized(u"commons-3"_s, QSize(3840, 2160));
        f.cacheSized(u"commons-4"_s, QSize());
        f.cacheSized(u"commons-5"_s, QSize(), true);
        f.slideshow.setActive(true);
        // Measured once, from the header: the source's word is replaced.
        const QJsonObject details = f.cache.details(u"commons-2"_s);
        QCOMPARE(details.value(u"width"_s).toInt(), 1440);
        QVERIFY(details.value(u"measured"_s).toBool());
        QVERIFY(!f.cache.details(u"commons-5"_s).contains(u"measured"_s)); // a video is not
        // Two good enough (a 4K picture and the video): too few, so everything plays.
        QCOMPARE(f.pictures(),
            (QJsonObject { { u"total"_s, 5 }, { u"eligible"_s, 2 }, { u"too_small"_s, 2 },
                { u"unknown_size"_s, 1 }, { u"showing_all"_s, true } }));
        QCOMPARE(f.slideshow.playlistItems().size(), 5);
        QVERIFY(f.bridge.hasPicture());
        // One more: three good enough, and only they play.
        f.cacheSized(u"commons-6"_s, QSize(4032, 3024));
        f.configure({ { u"min_resolution"_s, u"hd"_s } });
        QCOMPARE(f.pictures().value(u"eligible"_s).toInt(), 4);
        f.configure({ { u"min_resolution"_s, u"4k"_s } });
        QCOMPARE(f.pictures(),
            (QJsonObject { { u"total"_s, 6 }, { u"eligible"_s, 3 }, { u"too_small"_s, 2 },
                { u"unknown_size"_s, 1 }, { u"showing_all"_s, false } }));
        QStringList playing = f.slideshow.playlistItems();
        playing.sort();
        QCOMPARE(playing, (QStringList { u"commons-3"_s, u"commons-5"_s, u"commons-6"_s }));
        // Any: all of them, as before the setting existed.
        f.configure({ { u"min_resolution"_s, u"any"_s } });
        QCOMPARE(f.slideshow.playlistItems().size(), 6);
        QCOMPARE(f.pictures().value(u"eligible"_s).toInt(), 6);
        QCOMPARE(f.pictures().value(u"showing_all"_s).toBool(), false);
    }

    void nothingGoodEnoughStillShowsPictures()
    {
        Fixture f;
        f.configure({ { u"collection"_s, u"mountains"_s }, { u"min_resolution"_s, u"4k"_s } });
        f.cacheSized(u"commons-1"_s, QSize(1920, 1080));
        f.cacheSized(u"commons-2"_s, QSize(1280, 720));
        f.slideshow.setActive(true);
        QVERIFY(f.bridge.hasPicture());
        QCOMPARE(f.pictures().value(u"eligible"_s).toInt(), 0);
        QCOMPARE(f.pictures().value(u"showing_all"_s).toBool(), true);
        // With nothing cached at all, the gradient, as always.
        f.slideshow.clearCache();
        f.slideshow.setActive(false);
        Fixture empty;
        empty.configure({ { u"min_resolution"_s, u"4k"_s } });
        empty.slideshow.setActive(true);
        QVERIFY(!empty.bridge.hasPicture());
        QCOMPARE(empty.pictures().value(u"total"_s).toInt(), 0);
        QCOMPARE(empty.pictures().value(u"showing_all"_s).toBool(), false);
    }

    void aNewScreenSizeJudgesAgain()
    {
        Fixture f;
        f.configure({ { u"collection"_s, u"mountains"_s }, { u"min_resolution"_s, u"screen"_s } });
        for (int i = 0; i < 3; ++i) {
            f.cacheSized(u"commons-hd%1"_s.arg(i), QSize(1920, 1080));
            f.cacheSized(u"commons-uhd%1"_s.arg(i), QSize(3840, 2160));
        }
        // Not known yet: as 1080p.
        f.slideshow.setActive(true);
        QCOMPARE(f.pictures().value(u"eligible"_s).toInt(), 6);
        f.slideshow.setScreenPixels(QSize(3841, 2160));
        QCOMPARE(f.slideshow.screenPixels(), QSize(3841, 2160));
        QCOMPARE(f.pictures().value(u"eligible"_s).toInt(), 3);
        QCOMPARE(f.slideshow.playlistItems().size(), 3);
        f.slideshow.setScreenPixels(QSize(3841, 2160)); // the same: nothing to do
        f.slideshow.setScreenPixels(QSize(1920, 1080));
        QCOMPARE(f.slideshow.screenPixels(), QSize(1920, 1080));
        QCOMPARE(f.pictures().value(u"eligible"_s).toInt(), 6);
    }

    void immichFetchesWhatTheScreenNeeds_data()
    {
        QTest::addColumn<QString>("option");
        QTest::addColumn<QSize>("screen");
        QTest::addColumn<bool>("canDownload");
        QTest::addColumn<QByteArray>("size");
        QTest::addColumn<QSize>("measured");
        QTest::addColumn<bool>("eligible");
        // A 4K screen needs more than the preview even with "any".
        QTest::newRow("any, 4K screen") << u"any"_s << QSize(3841, 2160) << true
                                        << QByteArray("fullsize") << QSize(6000, 4000) << true;
        QTest::newRow("any, 720p screen") << u"any"_s << QSize(1280, 720) << true
                                          << QByteArray("preview") << QSize(1440, 960) << true;
        QTest::newRow("hd, 720p screen") << u"hd"_s << QSize(1280, 720) << true
                                         << QByteArray("fullsize") << QSize(6000, 4000) << true;
        QTest::newRow("4k") << u"4k"_s << QSize(3841, 2160) << true << QByteArray("fullsize")
                            << QSize(6000, 4000) << true;
        // The key may not download originals: the preview comes, and it is too small.
        QTest::newRow("4k, no asset.download")
            << u"4k"_s << QSize(3841, 2160) << false << QByteArray("fullsize") << QSize(1440, 960)
            << false;
    }

    void immichFetchesWhatTheScreenNeeds()
    {
        QFETCH(QString, option);
        QFETCH(QSize, screen);
        QFETCH(bool, canDownload);
        QFETCH(QByteArray, size);
        QFETCH(QSize, measured);
        QFETCH(bool, eligible);
        FakeImmich server;
        fake::FakeAsset big { FakeImmich::uuid(1) };
        big.size = QSize(6000, 4000);
        // Too small by what the server says: never downloaded unless the setting is "any".
        fake::FakeAsset small { FakeImmich::uuid(2) };
        small.size = QSize(1600, 1200);
        server.assets = { big, small };
        if (!canDownload)
            server.permissions.remove(u"asset.download"_s);
        Fixture f;
        f.slideshow.setScreenPixels(screen);
        f.useImmich(server.base(), { { u"min_resolution"_s, option } });
        f.slideshow.setActive(true);
        f.drain(4);
        const QString key = u"immich-"_s + FakeImmich::uuid(1);
        QVERIFY(f.cache.contains(key));
        QCOMPARE(f.cache.contains(u"immich-"_s + FakeImmich::uuid(2)), option == u"any"_s);
        QCOMPARE(MediaItem::fromDetails(key, f.cache.details(key)).size, measured);
        int asked = 0;
        for (const fake::SeenRequest &request : std::as_const(server.server.requests)) {
            if (request.target.startsWith(
                    "/api/assets/" + FakeImmich::uuid(1).toUtf8() + "/thumbnail"))
                asked += request.target.endsWith("size=" + size) ? 1 : 0;
        }
        QCOMPARE(asked, 1);
        QCOMPARE(f.slideshow.playlistItems().contains(key),
            eligible || option == u"any"_s || f.pictures().value(u"showing_all"_s).toBool());
        QCOMPARE(f.pictures().value(u"too_small"_s).toInt(), eligible ? 0 : 1);
    }
};

QTEST_MAIN(TestSlideshow)
#include "test_slideshow.moc"
