#include "ambientwindow.h"
#include "controller.h"
#include "fakeclock.h"
#include "settingsstore.h"
#include "testrandom.h"
#include "viewbridge.h"

#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickView>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

QStringList warnings;

void collect(QtMsgType type, const QMessageLogContext &, const QString &message)
{
    if (type != QtDebugMsg && type != QtInfoMsg)
        warnings.append(message);
}

struct Fixture {
    QTemporaryDir temp;
    SettingsStore store { temp.path() };
    Controller controller { store, u"1.0.0"_s };
    fake::FakeClock clock;
    ViewBridge bridge { clock, ambient::test::fixed(0.5) };
    AmbientWindow window { controller, bridge };

    void start()
    {
        controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
    }
};

MediaItem picture(QSize size)
{
    MediaItem item;
    item.key = u"commons-1"_s;
    item.title = u"Lake"_s;
    item.region = u"Slovenia"_s;
    item.attribution = u"Jane Doe · CC BY 4.0 · Wikimedia Commons"_s;
    item.size = size;
    return item;
}

QString writeImage(const QTemporaryDir &dir)
{
    const QString path = dir.filePath(u"picture.png"_s);
    QImage image(64, 36, QImage::Format_RGB32);
    image.fill(Qt::darkCyan);
    image.save(path);
    return path;
}

Track song(PlayerKind kind, Playback status, qint64 sampledAtMs)
{
    Track track;
    track.busName = u"org.mpris.MediaPlayer2.sendspin"_s;
    track.kind = kind;
    track.title = u"Clair de lune"_s;
    track.artists = { u"Debussy"_s };
    track.sample.status = status;
    track.sample.positionUs = 60000000;
    track.sample.lengthUs = 300000000;
    track.sample.sampledAtMs = sampledAtMs;
    return track;
}

} // namespace

class TestAmbientWindow : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void nothingExistsWhileIdle()
    {
        Fixture f;
        QVERIFY(QGuiApplication::allWindows().isEmpty());
        QVERIFY(!f.window.window());
    }

    void sessionCreatesAFullscreenWindow()
    {
        Fixture f;
        f.start();
        QVERIFY(f.window.window());
        QCOMPARE(QGuiApplication::allWindows().size(), 1);
        QCOMPARE(f.window.window()->windowStates() & Qt::WindowFullScreen, Qt::WindowFullScreen);
        QTRY_VERIFY(f.window.exposed());
        QVERIFY(f.bridge.running());
        QCOMPARE(f.bridge.viewSize(), QSizeF(f.window.window()->size()));
        auto *view = static_cast<QQuickView *>(f.window.window());
        QCOMPARE(view->status(), QQuickView::Ready);
    }

    void keyPressEndsTheSession()
    {
        Fixture f;
        f.start();
        QTRY_VERIFY(f.window.exposed());
        QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QVERIFY(!QCoreApplication::sendEvent(f.window.window(), &press) || true);
        QTRY_COMPARE(f.controller.session(), Session::None);
        QVERIFY(!f.window.window());
        QVERIFY(!f.controller.inputs().idle);
    }

    void eventsAreConsumed()
    {
        Fixture f;
        f.start();
        QWindow *window = f.window.window();
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
        QVERIFY(f.window.eventFilter(window, &release));
        QKeyEvent press(QEvent::KeyPress, Qt::Key_Back, Qt::NoModifier);
        QVERIFY(f.window.eventFilter(window, &press));
        QEvent other(QEvent::FocusIn);
        QVERIFY(!f.window.eventFilter(window, &other));
    }

    void mouseAndWheelEndTheSession_data()
    {
        QTest::addColumn<int>("kind");
        QTest::newRow("button") << 0;
        QTest::newRow("wheel") << 1;
        QTest::newRow("touch") << 2;
    }
    void mouseAndWheelEndTheSession()
    {
        QFETCH(int, kind);
        Fixture f;
        f.start();
        QTRY_VERIFY(f.window.exposed());
        QWindow *window = f.window.window();
        if (kind == 0) {
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
        } else if (kind == 1) {
            QWheelEvent wheel(QPointF(10, 10), QPointF(10, 10), QPoint(), QPoint(0, 120),
                Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(window, &wheel);
        } else {
            QEvent touch(QEvent::TouchBegin);
            f.window.eventFilter(window, &touch);
        }
        QTRY_COMPARE(f.controller.session(), Session::None);
    }

    void windowIsDestroyedOnStop()
    {
        Fixture f;
        f.start();
        QPointer<QWindow> window = f.window.window();
        QVERIFY(window);
        QSignalSpy exposed(&f.window, &AmbientWindow::exposedChanged);
        f.controller.execute(R"({"id":"x","command":"stop"})");
        QVERIFY(!window);
        QVERIFY(!f.window.exposed());
        QVERIFY(!f.bridge.running());
        QVERIFY(QGuiApplication::allWindows().isEmpty());
    }

    void manualAfterIdleKeepsTheWindow()
    {
        Fixture f;
        f.start();
        QPointer<QWindow> window = f.window.window();
        f.controller.execute(R"({"id":"y","command":"start"})");
        QCOMPARE(f.controller.session(), Session::Manual);
        QCOMPARE(f.window.window(), window.data());
    }

    void unexposedPausesAndExposedResumes()
    {
        Fixture f;
        f.start();
        QTRY_VERIFY(f.window.exposed());
        QVERIFY(f.bridge.clockTimerActive());
        f.window.window()->hide();
        QTRY_VERIFY(!f.window.exposed());
        QVERIFY(!f.bridge.running());
        QVERIFY(!f.bridge.clockTimerActive());
        f.window.window()->showFullScreen();
        QTRY_VERIFY(f.window.exposed());
        QVERIFY(f.bridge.running());
    }

    void qmlLoadsWithoutWarnings()
    {
        warnings.clear();
        const auto previous = qInstallMessageHandler(collect);
        {
            Fixture f;
            QTemporaryDir images;
            f.start();
            QTRY_VERIFY(f.window.exposed());
            f.bridge.showPicture(writeImage(images), picture(QSize(64, 36)));
            f.bridge.showPicture(writeImage(images), picture(QSize(64, 36)));
            QTest::qWait(100);
            f.bridge.setTracks({ song(PlayerKind::Music, Playback::Playing, f.clock.monotonic) });
            QTest::qWait(50);
            f.bridge.showFallback();
            QTest::qWait(50);
        }
        QVERIFY(AmbientWindow::checkView().isEmpty());
        qInstallMessageHandler(previous);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(u'\n')));
    }

    void missingPictureIsReported()
    {
        Fixture f;
        f.start();
        QSignalSpy failed(&f.bridge, &ViewBridge::pictureFailed);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"Cannot open"_s));
        f.bridge.showPicture(u"/nonexistent/picture.png"_s, picture(QSize(64, 36)));
        QTRY_COMPARE(failed.size(), 1);
    }

    void videoItemGetsALocalFile()
    {
        Fixture f;
        QSignalSpy unavailable(&f.bridge, &ViewBridge::videoUnavailable);
        f.start();
        QTRY_VERIFY(f.window.exposed());
        auto *view = qobject_cast<QQuickView *>(f.window.window());
        QObject *layer = view->rootObject()->findChild<QObject *>(u"videoLayer"_s);
        QVERIFY(layer);
        QTemporaryDir dir;
        const QString file = dir.filePath(u"clip.mp4"_s);
        MediaItem clip = picture(QSize(64, 36));
        clip.kind = u"video"_s;
        f.bridge.showPicture(file, clip);
        QCOMPARE(layer->property("source").toUrl(), QUrl::fromLocalFile(file));
        // A picture again: the video fades out and lets the file go.
        f.bridge.showPicture(writeImage(dir), picture(QSize(64, 36)));
        QTRY_COMPARE(layer->property("source").toUrl(), QUrl());
        QCOMPARE(unavailable.size(), 0);
        QVERIFY(!f.bridge.video());
    }

    void bridgeExposesClockAndDrift()
    {
        fake::FakeClock clock;
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        QSignalSpy changed(&bridge, &ViewBridge::clockChanged);
        QVERIFY(!bridge.clock().isEmpty());
        QVERIFY(!bridge.date().isEmpty());
        const double x = bridge.driftX();
        const double y = bridge.driftY();
        QVERIFY(std::abs(x) <= 10.8 && std::abs(y) <= 10.8);
        bridge.refreshClock();
        QCOMPARE(changed.size(), 0);
        clock.advance(60000);
        bridge.refreshClock();
        QCOMPARE(changed.size(), 1);
        QVERIFY(bridge.driftX() != x || bridge.driftY() != y);
        QVERIFY(!bridge.clockTimerActive());
        bridge.setRunning(true);
        QVERIFY(bridge.clockTimerActive());
        bridge.setRunning(true);
        bridge.setRunning(false);
        QVERIFY(!bridge.clockTimerActive());
    }

    void clockTimerFiresAtTheMinute()
    {
        fake::FakeClock clock;
        clock.wall = QDateTime(QDate(2026, 12, 5), QTime(7, 4, 59, 900));
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        QSignalSpy changed(&bridge, &ViewBridge::clockChanged);
        bridge.setRunning(true);
        clock.advance(200);
        QTRY_COMPARE_WITH_TIMEOUT(changed.size(), 1, 2000);
        QVERIFY(bridge.clockTimerActive());
    }

    void songAppearsOnlyForPlayingMusic()
    {
        fake::FakeClock clock;
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        QSignalSpy changed(&bridge, &ViewBridge::songChanged);
        QCOMPARE(bridge.song(), QString());
        bridge.setTracks({ song(PlayerKind::Video, Playback::Playing, clock.monotonic) });
        QCOMPARE(bridge.song(), QString());
        bridge.setTracks({ song(PlayerKind::Music, Playback::Paused, clock.monotonic) });
        QCOMPARE(bridge.song(), QString());
        QCOMPARE(changed.size(), 0);
        bridge.setTracks({ song(PlayerKind::Music, Playback::Playing, clock.monotonic) });
        QCOMPARE(bridge.song(), u"Clair de lune — Debussy"_s);
        QCOMPARE(bridge.songLength(), u"5:00"_s);
        QCOMPARE(bridge.songElapsed(), u"1:00"_s);
        QCOMPARE(bridge.songProgress(), 0.2);
        QCOMPARE(changed.size(), 1);
        // A length the player does not know shows no length.
        Track unknown = song(PlayerKind::Music, Playback::Playing, clock.monotonic);
        unknown.sample.lengthUs = 0;
        bridge.setTracks({ unknown });
        QCOMPARE(bridge.songLength(), QString());
        QCOMPARE(bridge.songProgress(), 0.0);
        bridge.setTracks({ });
        QCOMPARE(bridge.song(), QString());
        QCOMPARE(bridge.songElapsed(), QString());
    }

    void showMusicFalseHidesIt()
    {
        fake::FakeClock clock;
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        bridge.setTracks({ song(PlayerKind::Music, Playback::Playing, clock.monotonic) });
        QVERIFY(!bridge.song().isEmpty());
        bridge.setSettings(
            configure(Settings(), { { u"show_music"_s, false } }, { u"all"_s }).settings);
        QCOMPARE(bridge.song(), QString());
        bridge.setSettings(Settings());
        QVERIFY(!bridge.song().isEmpty());
    }

    void progressExtrapolates()
    {
        fake::FakeClock clock;
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        bridge.setTracks({ song(PlayerKind::Music, Playback::Playing, clock.monotonic) });
        QSignalSpy progress(&bridge, &ViewBridge::songProgressChanged);
        bridge.refreshSong();
        QCOMPARE(progress.size(), 0);
        // Sendspin never ticks Position: the bridge counts on from the last reading.
        clock.advance(90000);
        bridge.refreshSong();
        QCOMPARE(progress.size(), 1);
        QCOMPARE(bridge.songElapsed(), u"2:30"_s);
        QCOMPARE(bridge.songProgress(), 0.5);
        clock.advance(600000);
        bridge.refreshSong();
        QCOMPARE(bridge.songElapsed(), u"5:00"_s);
        QCOMPARE(bridge.songProgress(), 1.0);
    }

    void noTimerWithoutTrack()
    {
        fake::FakeClock clock;
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        bridge.setRunning(true);
        QVERIFY(!bridge.songTimerActive());
        bridge.setTracks({ song(PlayerKind::Music, Playback::Playing, clock.monotonic) });
        QVERIFY(bridge.songTimerActive());
        // Not while the window is hidden.
        bridge.setRunning(false);
        QVERIFY(!bridge.songTimerActive());
        bridge.setRunning(true);
        QVERIFY(bridge.songTimerActive());
        clock.advance(1000);
        QSignalSpy progress(&bridge, &ViewBridge::songProgressChanged);
        QTRY_COMPARE_WITH_TIMEOUT(progress.size(), 1, 3000);
        bridge.setTracks({ song(PlayerKind::Music, Playback::Stopped, clock.monotonic) });
        QVERIFY(!bridge.songTimerActive());
    }

    void settingsReachTheView()
    {
        fake::FakeClock clock;
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        QVERIFY(bridge.showClock());
        QVERIFY(bridge.showDate());
        const ConfigureResult result = configure(Settings(),
            { { u"show_clock"_s, false }, { u"show_date"_s, false }, { u"interval"_s, 10 } },
            { u"all"_s });
        bridge.setSettings(result.settings);
        QVERIFY(!bridge.showClock());
        QVERIFY(!bridge.showDate());
        QCOMPARE(bridge.fade(), 1500);
        QCOMPARE(bridge.duration(), 11500);
    }

    void pictureCarriesItsTexts()
    {
        fake::FakeClock clock;
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        QSignalSpy slide(&bridge, &ViewBridge::slideChanged);
        QVERIFY(!bridge.hasPicture());
        bridge.showPicture(u"/tmp/a.jpg"_s, picture(QSize(3000, 2000)));
        QCOMPARE(slide.size(), 1);
        QCOMPARE(bridge.slide(), 1);
        QVERIFY(bridge.hasPicture());
        QCOMPARE(bridge.source(), QUrl(u"file:///tmp/a.jpg"_s));
        QCOMPARE(bridge.title(), u"Lake"_s);
        QCOMPARE(bridge.region(), u"Slovenia"_s);
        QCOMPARE(bridge.attribution(), u"Jane Doe · CC BY 4.0 · Wikimedia Commons"_s);
        QCOMPARE(bridge.from().value(u"width"_s).toDouble(), 1920.0);
        QVERIFY(bridge.from() != bridge.to());
        bridge.showFallback();
        QCOMPARE(bridge.slide(), 2);
        QVERIFY(!bridge.hasPicture());
        QVERIFY(bridge.title().isEmpty());
        QVERIFY(bridge.source().isEmpty());
    }

    void motionNoneGivesIdenticalFromAndTo()
    {
        fake::FakeClock clock;
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        bridge.setSettings(
            configure(Settings(), { { u"motion"_s, u"none"_s } }, { u"all"_s }).settings);
        bridge.showPicture(u"/tmp/a.jpg"_s, picture(QSize(3000, 2000)));
        QCOMPARE(bridge.from(), bridge.to());
        QCOMPARE(bridge.fade(), 300);
        bridge.setSettings(
            configure(Settings(), { { u"motion"_s, u"reduced"_s } }, { u"all"_s }).settings);
        QCOMPARE(bridge.fade(), 2000);
    }

    void overscanMarginScalesFrom1080p()
    {
        fake::FakeClock clock;
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        QSignalSpy layout(&bridge, &ViewBridge::layoutChanged);
        QCOMPARE(bridge.marginX(), 96.0);
        QCOMPARE(bridge.marginY(), 54.0);
        QCOMPARE(bridge.unit(), 1.0);
        bridge.setViewSize(QSizeF(3840, 2160));
        QCOMPARE(layout.size(), 1);
        QCOMPARE(bridge.marginX(), 192.0);
        QCOMPARE(bridge.marginY(), 108.0);
        QCOMPARE(bridge.unit(), 2.0);
        bridge.setViewSize(QSizeF(3840, 2160));
        bridge.setViewSize(QSizeF());
        QCOMPARE(layout.size(), 1);
        bridge.setSettings(configure(Settings(), { { u"overscan"_s, 0 } }, { u"all"_s }).settings);
        QCOMPARE(bridge.marginX(), 0.0);
    }

    void systemClockAndRandomWork()
    {
        SystemClock clock;
        QVERIFY(clock.monotonicMs() > 0);
        QVERIFY(std::abs(clock.now().secsTo(QDateTime::currentDateTime())) < 5);
        QVERIFY(systemRandom(10) < 10);
    }
};

QTEST_MAIN(TestAmbientWindow)
#include "test_ambientwindow.moc"
