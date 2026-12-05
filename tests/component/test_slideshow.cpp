#include "controller.h"
#include "fakeclock.h"
#include "fakescenic.h"
#include "httpclient.h"
#include "mediacache.h"
#include "scenicclient.h"
#include "settingsstore.h"
#include "slideshow.h"
#include "testrandom.h"
#include "viewbridge.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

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
    Slideshow slideshow { cache, scenic, bridge, controller, clock, ambient::test::seeded(7) };
    Settings slideshowSettings;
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
};

QTEST_MAIN(TestSlideshow)
#include "test_slideshow.moc"
