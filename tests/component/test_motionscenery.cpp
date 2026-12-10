#include "controller.h"
#include "endpoints.h"
#include "fakeclock.h"
#include "fakehttp.h"
#include "motionscenery.h"
#include "offlinestore.h"
#include "rangedfile.h"
#include "settingsstore.h"
#include "streamrelay.h"
#include "testrandom.h"
#include "viewbridge.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

constexpr double kFast = 4e9;

QJsonObject copy(const QUrl &url, int height, qint64 bytes, const QString &codec = u"vp9"_s)
{
    return { { u"url"_s, url.toString() }, { u"codec"_s, codec }, { u"width"_s, height * 16 / 9 },
        { u"height"_s, height }, { u"bytes"_s, double(bytes) } };
}

QJsonObject sceneJson(const QString &id, const QJsonArray &copies)
{
    return { { u"id"_s, id }, { u"title"_s, u"Waves at "_s + id }, { u"place"_s, u"A beach"_s },
        { u"kind"_s, u"shore"_s }, { u"creator"_s, u"Someone"_s },
        { u"licence"_s, u"CC BY-SA 4.0"_s },
        { u"licence_url"_s, u"https://creativecommons.org/licenses/by-sa/4.0/"_s },
        { u"source_url"_s, u"https://commons.wikimedia.org/wiki/File:"_s + id + u".webm"_s },
        { u"thumbnail"_s, u"https://upload.wikimedia.org/t/"_s + id + u".jpg"_s },
        { u"duration"_s, 40.0 }, { u"fps"_s, 30.0 }, { u"renditions"_s, copies } };
}

struct Fixture {
    explicit Fixture(int large = 4000, int small = 2000)
        : bigData(large, 'b'), smallData(small, 's')
    {
        host.setHandler([this](const fake::SeenRequest &request) -> std::optional<fake::Response> {
            if (request.path() == "/big.webm")
                return fake::rangedFile("/big.webm", bigData)(request);
            if (request.path() == "/small.webm")
                return fake::rangedFile("/small.webm", smallData)(request);
            return std::nullopt;
        });
        const QJsonArray scenes {
            sceneJson(u"waves"_s,
                { copy(host.url(u"/big.webm"_s), 1080, bigData.size()),
                    copy(host.url(u"/small.webm"_s), 480, smallData.size()) }),
            sceneJson(u"creek"_s, { copy(host.url(u"/small.webm"_s), 480, smallData.size()) }),
        };
        QString problem;
        catalogue = *parseCatalogue(
            QJsonDocument(QJsonObject { { u"format"_s, 1 }, { u"verified"_s, u"2026-12-09"_s },
                              { u"scenes"_s, scenes } })
                .toJson(),
            { host.origin(), u"https://upload.wikimedia.org"_s }, &problem);
        scenery.setScreenPixels({ 1920, 1080 });
        QObject::connect(&scenery, &MotionScenery::photosWanted, &scenery,
            [this](bool photos) { wanted.append(photos); });
    }

    void set(const QJsonObject &arguments)
    {
        const ConfigureResult result
            = configure(controller.settings(), arguments, { }, Origin::Local);
        QVERIFY(result.ok);
        QVERIFY(controller.applySettings(result.settings));
        scenery.setSettings(controller.settings());
    }

    QByteArray lastFetched() const
    {
        return host.requests.isEmpty() ? QByteArray() : host.requests.last().path();
    }

    QJsonObject footage() const { return controller.getState().value(u"footage"_s).toObject(); }

    // The player shows `seconds` of frames at 30 a second.
    void play(int seconds)
    {
        for (int i = 0; i < seconds * 30; ++i) {
            clock.advance(33);
            bridge.reportVideoFrame();
            if (i % 30 == 0)
                scenery.check();
        }
    }

    QByteArray bigData;
    QByteArray smallData;
    QTemporaryDir temp;
    fake::FakeHttp host;
    SettingsStore store { temp.filePath(u"config"_s) };
    Controller controller { store, u"1.0.0"_s };
    fake::FakeClock clock;
    ViewBridge bridge { clock, ambient::test::fixed(0.5) };
    StreamRelay relay { { host.origin() }, kFast };
    OfflineStore offline { temp.filePath(u"offline"_s), clock, { host.origin() }, kFast };
    Catalogue catalogue;
    MotionScenery scenery { catalogue, relay, offline, bridge, controller, clock };
    QList<bool> wanted;
};

} // namespace

class TestMotionScenery : public QObject {
    Q_OBJECT

    QTemporaryDir m_home;

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_home.isValid());
        fake::usePrivateFolders(m_home.path());
    }

    void photosStayTheDefault()
    {
        Fixture f;
        f.scenery.setSettings(f.controller.settings());
        QCOMPARE(f.footage().value("available"_L1), false);
        QCOMPARE(f.footage().value("scene"_L1).toString(), u"waves"_s);
        f.scenery.setActive(true);
        QVERIFY(f.scenery.showsPhotos());
        QVERIFY(!f.scenery.playing());
        QCOMPARE(f.relay.streams(), 0);
        QVERIFY(f.host.requests.isEmpty());
        QCOMPARE(&f.scenery.catalogue(), &f.catalogue);
        QCOMPARE(&f.scenery.relay(), &f.relay);
        QCOMPARE(&f.scenery.offline(), &f.offline);
        QCOMPARE(f.scenery.screenPixels(), QSize(1920, 1080));
    }

    // scenery = motion: a session streams the scene through memory, credits it like a photo, and
    // leaves no file behind.
    void aSessionStreamsTheScene()
    {
        const auto before = fake::persistentFiles();
        Fixture f;
        f.set({ { u"scenery"_s, u"motion"_s } });
        QCOMPARE(f.footage().value("available"_L1), true);
        QCOMPARE(f.footage().value("offline"_L1).toArray(), QJsonArray());
        f.scenery.setActive(true);
        QVERIFY(!f.scenery.showsPhotos());
        QVERIFY(f.scenery.playing());
        QCOMPARE(f.scenery.source().host(), u"127.0.0.1"_s);
        QCOMPARE(f.relay.streams(), 1);
        QCOMPARE(f.bridge.source(), f.scenery.source());
        QVERIFY(f.bridge.scene());
        const QJsonObject current = f.controller.getState().value(u"current"_s).toObject();
        QCOMPARE(current.value("kind"_L1).toString(), u"video"_s);
        QCOMPARE(current.value("title"_L1).toString(), u"Waves at waves"_s);
        QCOMPARE(current.value("attribution"_L1).toString(),
            u"Someone · CC BY-SA 4.0 · Wikimedia Commons"_s);
        // The copy for a 1080-line screen.
        QTRY_COMPARE(f.relay.filled(f.scenery.source()), f.bigData.size());
        QCOMPARE(f.host.requests.first().path(), QByteArray("/big.webm"));

        // Smooth playback proves itself; the session ends and the stream is freed.
        f.play(20);
        QCOMPARE(f.scenery.guard().failures(), 0);
        QVERIFY(f.scenery.playing());
        f.scenery.setActive(false);
        QVERIFY(!f.scenery.playing());
        QCOMPARE(f.relay.streams(), 0);
        QCOMPARE(f.relay.bufferedBytes(), 0);
        f.scenery.setActive(false); // no change
        QCOMPARE(fake::newFiles(before).filter(u".webm"_s), QStringList());
        QCOMPARE(fake::newFiles(before).filter(u"offline"_s), QStringList());
    }

    void stillMotionMeansPhotos()
    {
        Fixture f;
        f.set({ { u"scenery"_s, u"motion"_s }, { u"motion"_s, u"none"_s } });
        QCOMPARE(f.footage().value("available"_L1), false);
        f.scenery.setActive(true);
        QVERIFY(f.scenery.showsPhotos());
        // Reduced motion plays the footage, without a pan.
        f.set({ { u"motion"_s, u"reduced"_s } });
        QVERIFY(f.scenery.playing());
        QCOMPARE(f.wanted, QList<bool> { false });
        // Back to still: the photos.
        f.set({ { u"motion"_s, u"none"_s } });
        QVERIFY(!f.scenery.playing());
        QCOMPARE(f.wanted, (QList<bool> { false, true }));
        QCOMPARE(f.relay.streams(), 0);
    }

    void choosingAnotherSceneSwitchesAtOnce()
    {
        Fixture f;
        f.set({ { u"scenery"_s, u"motion"_s } });
        f.scenery.setActive(true);
        const QUrl first = f.scenery.source();
        f.set({ { u"scene"_s, u"creek"_s } });
        QVERIFY(f.scenery.source() != first);
        QCOMPARE(f.relay.streams(), 1);
        QCOMPARE(f.scenery.scene()->id, u"creek"_s);
        QCOMPARE(f.footage().value("scene"_L1).toString(), u"creek"_s);
        QCOMPARE(
            f.controller.getState().value(u"current"_s).toObject().value("title"_L1).toString(),
            u"Waves at creek"_s);
        // A setting that does not concern the scenery changes nothing.
        f.set({ { u"show_clock"_s, false } });
        QCOMPARE(f.relay.streams(), 1);
        // An unknown scene: the first one.
        f.set({ { u"scene"_s, u"gone"_s } });
        QCOMPARE(f.scenery.scene()->id, u"waves"_s);
        // Photos again.
        f.set({ { u"scenery"_s, u"photos"_s } });
        QVERIFY(!f.scenery.playing());
        QCOMPARE(f.wanted, QList<bool> { true });
    }

    // Dropped frames on the large copy: the smaller copy next; the smallest fails too: the
    // photos, and motion is tried again after the wait.
    void unsmoothPlaybackStepsDownThenFallsBack()
    {
        Fixture f;
        f.set({ { u"scenery"_s, u"motion"_s } });
        f.scenery.setActive(true);
        QTRY_COMPARE(f.lastFetched(), QByteArray("/big.webm"));
        // No frame within the start time.
        f.clock.advance(kStartMs + 1);
        f.scenery.check();
        QVERIFY(f.scenery.playing());
        QTRY_COMPARE(f.lastFetched(), QByteArray("/small.webm"));
        QCOMPARE(f.scenery.guard().maxHeight(), 1079);
        QCOMPARE(f.relay.streams(), 1);
        // The player fails on the smallest.
        f.bridge.reportPictureFailed();
        QVERIFY(!f.scenery.playing());
        QVERIFY(f.scenery.showsPhotos());
        QCOMPARE(f.wanted, QList<bool> { true });
        QCOMPARE(f.relay.streams(), 0);
        QCOMPARE(f.footage().value("available"_L1), false);
        // Before the wait is over nothing changes; then the footage is back.
        f.clock.advance(motionBackoffMs(1) - 1);
        f.scenery.check();
        QVERIFY(!f.scenery.playing());
        f.clock.advance(1);
        f.scenery.check();
        QVERIFY(f.scenery.playing());
        QCOMPARE(f.wanted, (QList<bool> { true, false }));
        QCOMPARE(f.footage().value("available"_L1), true);
        // Still capped at the smaller copy.
        QTRY_COMPARE(f.lastFetched(), QByteArray("/small.webm"));
        QCOMPARE(f.host.count("/big.webm"), 1);
        // Its frames prove it: the waits start over.
        f.play(20);
        QCOMPARE(f.scenery.guard().failures(), 0);
    }

    // The network is down: the photos at once, for the whole wait.
    void noNetworkMeansPhotos()
    {
        Fixture f;
        f.set({ { u"scenery"_s, u"motion"_s } });
        f.host.setHandler([](const fake::SeenRequest &) { return fake::Response { 503, "busy" }; });
        f.scenery.setActive(true);
        QTRY_VERIFY(f.scenery.showsPhotos());
        QCOMPARE(f.wanted, QList<bool> { true });
        QCOMPARE(f.scenery.guard().maxHeight(), 0); // not the copy's fault
        QCOMPARE(f.footage().value("available"_L1), false);
        // The wait ends outside a session: footage is available again, nothing plays.
        f.scenery.setActive(false);
        f.clock.advance(motionBackoffMs(1));
        f.scenery.check();
        QCOMPARE(f.footage().value("available"_L1), true);
        QVERIFY(!f.scenery.playing());
        // A stream of another URL failing is not this one's business.
        f.scenery.setActive(true);
        QVERIFY(f.scenery.playing());
        Q_EMIT f.relay.failed(QUrl(u"http://127.0.0.1:1/other.webm"_s));
        QVERIFY(f.scenery.playing());
    }

    void aStreamThatCannotOpenFallsBack()
    {
        Fixture f;
        // The catalogue's host is not among the relay's origins.
        StreamRelay closed({ u"https://example.org"_s }, kFast);
        MotionScenery scenery(f.catalogue, closed, f.offline, f.bridge, f.controller, f.clock);
        scenery.setScreenPixels({ 1920, 1080 });
        const ConfigureResult result
            = configure(f.controller.settings(), { { u"scenery"_s, u"motion"_s } }, { });
        scenery.setSettings(result.settings);
        scenery.setActive(true);
        QVERIFY(scenery.showsPhotos());
        QVERIFY(!scenery.playing());
    }

    void stallsAndDroppedFramesAreCaught()
    {
        Fixture f;
        f.set({ { u"scenery"_s, u"motion"_s }, { u"scene"_s, u"creek"_s } });
        f.scenery.setActive(true);
        f.play(3);
        f.clock.advance(kStallMs + 1);
        f.scenery.check();
        QVERIFY(f.scenery.showsPhotos());
        QCOMPARE(f.scenery.guard().failures(), 1);
    }

    // A downloaded scene plays from its file: no stream, nothing fetched.
    void anOfflineCopyPlaysFromItsFile()
    {
        Fixture f;
        QSignalSpy finished(&f.offline, &OfflineStore::finished);
        QString problem;
        const Scene &waves = *f.catalogue.find(u"waves"_s);
        QVERIFY(f.offline.download(u"waves"_s, waves.renditions.last(), &problem));
        QVERIFY(finished.wait(10000));
        QCOMPARE(f.footage().value("offline"_L1).toArray(), QJsonArray { u"waves"_s });
        f.set({ { u"scenery"_s, u"motion"_s } });
        const qsizetype fetched = f.host.requests.size();
        f.scenery.setActive(true);
        QVERIFY(f.scenery.playing());
        QVERIFY(f.scenery.source().isLocalFile());
        QCOMPARE(f.scenery.source().toLocalFile(), f.offline.filePath(u"waves"_s));
        QCOMPARE(f.relay.streams(), 0);
        QCOMPARE(f.host.requests.size(), fetched);
        QVERIFY(f.scenery.source().path().endsWith(u"waves-480p.vp9.webm"_s));
        // The player failing outside a session changes nothing; in one, it is a failure.
        f.scenery.setActive(false);
        f.bridge.reportPictureFailed(); // nothing plays: ignored
        f.scenery.setActive(true);
        f.bridge.reportPictureFailed();
        QVERIFY(f.scenery.showsPhotos());
        QCOMPARE(f.scenery.guard().maxHeight(), 0); // nothing smaller to step down to
    }

    void anOfflineCopyAboveTheCapIsNotUsed()
    {
        Fixture f;
        QSignalSpy finished(&f.offline, &OfflineStore::finished);
        QString problem;
        const Scene &waves = *f.catalogue.find(u"waves"_s);
        QVERIFY(f.offline.download(u"waves"_s, waves.renditions.first(), &problem));
        QVERIFY(finished.wait(10000));
        f.set({ { u"scenery"_s, u"motion"_s } });
        f.scenery.setActive(true);
        QVERIFY(f.scenery.source().isLocalFile());
        f.clock.advance(kStartMs + 1);
        f.scenery.check();
        // The 1080-line file did not play: the stream of the smaller copy does.
        QVERIFY(!f.scenery.source().isLocalFile());
        QTRY_COMPARE(f.lastFetched(), QByteArray("/small.webm"));
    }

    void anEmptyCatalogueOffersNothing()
    {
        Fixture f;
        Catalogue empty;
        MotionScenery scenery(empty, f.relay, f.offline, f.bridge, f.controller, f.clock);
        QVERIFY(!scenery.scene());
        QCOMPARE(scenery.status().scene, QString());
        QVERIFY(!scenery.available());
    }

    void theCatalogueIsLoaded()
    {
        // The shipped one, compiled in.
        QVERIFY(loadCatalogue(Endpoints().downloadOrigins).scenes.size() >= 5);
        // Without its origins it is refused (and the photos remain).
        QVERIFY(loadCatalogue({ }).scenes.isEmpty());
        // Tests name their own.
        QTemporaryDir temp;
        qputenv("PLASMA_AMBIENT_SCENERY", temp.filePath(u"missing.json"_s).toLocal8Bit());
        QVERIFY(loadCatalogue(Endpoints().downloadOrigins).scenes.isEmpty());
        qunsetenv("PLASMA_AMBIENT_SCENERY");
    }
};

QTEST_MAIN(TestMotionScenery)
#include "test_motionscenery.moc"
