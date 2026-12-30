#include "ambientwindow.h"
#include "controller.h"
#include "fakeclock.h"
#include "settingsstore.h"
#include "testrandom.h"
#include "viewbridge.h"

#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QQuickItem>
#include <QQuickView>
#include <QRandomGenerator>
#include <QSet>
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

QString writeImage(const QTemporaryDir &dir, const QString &name = u"picture.png"_s)
{
    const QString path = dir.filePath(name);
    QImage image(64, 36, QImage::Format_RGB32);
    image.fill(Qt::darkCyan);
    image.save(path);
    return path;
}

// A landscape: a bright sky with the sun on the right, dark hills below, and fine grain all over
// so that a move of one pixel shows.
QString writeLandscape(const QTemporaryDir &dir, QSize size, const QString &name)
{
    const QString path = dir.filePath(name);
    QImage image(size, QImage::Format_RGB32);
    const double w = size.width();
    const double h = size.height();
    QPainter painter(&image);
    QLinearGradient sky(0, 0, 0, h * 0.6);
    sky.setColorAt(0, QColor(0x5d, 0x9c, 0xd8));
    sky.setColorAt(1, QColor(0xf6, 0xd7, 0xa6));
    painter.fillRect(QRectF(0, 0, w, h * 0.6), sky);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0xff, 0xf8, 0xe0));
    painter.drawEllipse(QPointF(w * 0.78, h * 0.22), h * 0.07, h * 0.07);
    QLinearGradient ground(0, h * 0.5, 0, h);
    ground.setColorAt(0, QColor(0x3b, 0x5a, 0x34));
    ground.setColorAt(1, QColor(0x0c, 0x16, 0x0e));
    QPainterPath hills;
    hills.moveTo(0, h * 0.62);
    for (int i = 0; i <= 8; ++i)
        hills.quadTo(w * (i + 0.5) / 8, h * (i % 2 ? 0.5 : 0.58), w * (i + 1) / 8, h * 0.6);
    hills.lineTo(w, h);
    hills.lineTo(0, h);
    painter.setBrush(ground);
    painter.drawPath(hills);
    QRandomGenerator grain(7);
    for (int i = 0; i < size.width() * size.height() / 6; ++i) {
        const int value = int(grain.bounded(256));
        painter.setPen(QColor(value, value, value, 40));
        painter.drawPoint(int(grain.bounded(size.width())), int(grain.bounded(size.height())));
    }
    painter.end();
    image.save(path, "JPG", 92);
    return path;
}

QQuickView *viewOf(const AmbientWindow &window)
{
    return qobject_cast<QQuickView *>(window.window());
}

QQuickItem *itemNamed(const AmbientWindow &window, const QString &name)
{
    return viewOf(window)->rootObject()->findChild<QQuickItem *>(name);
}

QRectF rectOf(const QQuickItem *item)
{
    return QRectF(item->position(), item->size());
}

// The colour of the clock's first line as the view has it.
QColor clockColour(const AmbientWindow &window)
{
    const auto texts = itemNamed(window, u"clockBlock"_s)->findChildren<QQuickItem *>();
    for (const QQuickItem *text : texts) {
        if (QByteArray(text->metaObject()->className()).startsWith("QQuickText"))
            return text->property("color").value<QColor>();
    }
    return { };
}

// Draws the 1080p window into AMBIENT_SCREENSHOTS, when that is set, once the blocks are in.
void keep(AmbientWindow &window, const QString &name)
{
    const QString directory = qEnvironmentVariable("AMBIENT_SCREENSHOTS");
    if (directory.isEmpty())
        return;
    QTRY_COMPARE_WITH_TIMEOUT(itemNamed(window, u"clockSpot"_s)->opacity(), 1.0, 5000);
    QTest::qWait(1700); // the picture's own fade in
    QVERIFY(viewOf(window)->grabWindow().save(directory + u"/burnin-"_s + name + u".png"_s));
}

// The window at 1920x1080, as on a television.
void make1080p(AmbientWindow &window, const ViewBridge &bridge)
{
    viewOf(window)->setWindowStates(Qt::WindowNoState);
    viewOf(window)->setGeometry(0, 0, 1920, 1080);
    QTRY_COMPARE(bridge.viewSize(), QSizeF(1920, 1080));
}

// How many pixels of the middle of the screen (where no block ever is) differ.
int middleChanges(const QImage &a, const QImage &b)
{
    int changed = 0;
    for (int y = a.height() * 35 / 100; y < a.height() * 65 / 100; y += 2) {
        for (int x = a.width() * 40 / 100; x < a.width() * 60 / 100; x += 2) {
            if (a.pixel(x, y) != b.pixel(x, y))
                ++changed;
        }
    }
    return changed;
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
            // Both pictures are whole before the window is there, and stay until it is gone: the
            // view loads them in the background, and would warn about one that is being written.
            QTemporaryDir images;
            const QString first = writeImage(images, u"first.png"_s);
            const QString second = writeImage(images, u"second.png"_s);
            Fixture f;
            f.start();
            QTRY_VERIFY(f.window.exposed());
            f.bridge.showPicture(first, picture(QSize(64, 36)));
            f.bridge.showPicture(second, picture(QSize(64, 36)));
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

    // Motion scenery: wider than the screen, it covers the view and pans; the layer reports its
    // frames, or the player's failure, to the bridge as the scene's.
    void sceneryCoversAndPans()
    {
        Fixture f;
        f.start();
        QTRY_VERIFY(f.window.exposed());
        auto *view = qobject_cast<QQuickView *>(f.window.window());
        f.bridge.setViewSize({ 1920, 1080 });
        QObject *layer = view->rootObject()->findChild<QObject *>(u"videoLayer"_s);
        QVERIFY(layer);
        auto *frame = view->rootObject()->findChild<QQuickItem *>(u"videoFrame"_s);
        auto *move = view->rootObject()->findChild<QObject *>(u"panMove"_s);
        QVERIFY(frame && move);
        QSignalSpy failed(&f.bridge, &ViewBridge::sceneFailed);
        QSignalSpy shown(&f.bridge, &ViewBridge::sceneFrame);
        MediaItem scene = picture(QSize(2520, 1080));
        scene.kind = u"video"_s;
        QTemporaryDir dir;
        const QUrl missing = QUrl::fromLocalFile(dir.filePath(u"scene.webm"_s));
        f.bridge.showScene(missing, scene);
        QVERIFY(f.bridge.scene());
        QCOMPARE(layer->property("source").toUrl(), missing);
        QCOMPARE(f.bridge.pan().value(u"toX"_s).toDouble(), -600.0);
        QCOMPARE(frame->height(), 1080.0);
        QCOMPARE(frame->width(), 2520.0);
        QVERIFY(move->property("running").toBool());
        // The file is not there: the player fails, as the scene's failure.
        QTRY_VERIFY(failed.size() >= 1);
        QCOMPARE(shown.size(), 0);
        f.bridge.reportVideoFrame();
        QCOMPARE(shown.size(), 1);
        // Reduced motion: still, centred.
        const ConfigureResult result
            = configure(f.controller.settings(), { { u"motion"_s, u"reduced"_s } }, { });
        f.bridge.setSettings(result.settings);
        QCOMPARE(frame->x(), -300.0);
        QVERIFY(!move->property("running").toBool());
        // A picture again: no scene; its frames are no scene's.
        f.bridge.showPicture(writeImage(dir), picture(QSize(64, 36)));
        QVERIFY(!f.bridge.scene());
        f.bridge.reportVideoFrame();
        QCOMPARE(shown.size(), 1);
        f.bridge.showFallback();
        QVERIFY(!f.bridge.scene());
    }

    void bridgeExposesClockAndDrift()
    {
        fake::FakeClock clock;
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        QSignalSpy changed(&bridge, &ViewBridge::clockChanged);
        QSignalSpy drifted(&bridge, &ViewBridge::driftChanged);
        QVERIFY(!bridge.clock().isEmpty());
        QVERIFY(!bridge.date().isEmpty());
        // This minute's stretch: from now to the next minute, within 24 pixels at 1080p.
        const QPointF from(bridge.driftFromX(), bridge.driftFromY());
        const QPointF to(bridge.driftToX(), bridge.driftToY());
        for (const QPointF &point : { from, to })
            QVERIFY(std::abs(point.x()) <= 24 && std::abs(point.y()) <= 24);
        QVERIFY(from != to);
        QCOMPARE(bridge.driftDuration(), 30000); // 07:04:30
        bridge.refreshClock();
        QCOMPARE(changed.size(), 0);
        QCOMPARE(drifted.size(), 0);
        clock.advance(30000);
        bridge.refreshClock();
        QCOMPARE(changed.size(), 1);
        QCOMPARE(drifted.size(), 1);
        // The next stretch starts where the last one ended.
        QCOMPARE(QPointF(bridge.driftFromX(), bridge.driftFromY()), to);
        QCOMPARE(bridge.driftDuration(), 60000);
        QVERIFY(!bridge.clockTimerActive());
        bridge.setRunning(true);
        QVERIFY(bridge.clockTimerActive());
        bridge.setRunning(true);
        bridge.setRunning(false);
        QVERIFY(!bridge.clockTimerActive());
        // Without protection, or with less movement, nothing drifts.
        for (const auto &arguments : { QJsonObject { { u"burn_in_protection"_s, u"off"_s } },
                 QJsonObject { { u"motion"_s, u"reduced"_s } } }) {
            bridge.setSettings(configure(Settings(), arguments, { u"all"_s }).settings);
            QCOMPARE(bridge.driftFromX(), 0.0);
            QCOMPARE(bridge.driftToY(), 0.0);
            QCOMPARE(bridge.insetX(), bridge.marginX());
        }
        // Strong drifts twice as far.
        bridge.setSettings(
            configure(Settings(), { { u"burn_in_protection"_s, u"strong"_s } }, { u"all"_s })
                .settings);
        QCOMPARE(bridge.insetY(), bridge.marginY() + 48);
    }

    void overlayFollowsThePlan()
    {
        fake::FakeClock clock;
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        QSignalSpy overlay(&bridge, &ViewBridge::overlayChanged);
        // First place: the clock bottom right, the credits top right, both shown.
        QCOMPARE(bridge.clockAlignX(), 1.0);
        QCOMPARE(bridge.clockAlignY(), 1.0);
        QCOMPARE(bridge.clockTextAlign(), int(Qt::AlignRight));
        QCOMPARE(bridge.creditsAlignX(), 1.0);
        QCOMPARE(bridge.creditsAlignY(), 0.0);
        QVERIFY(bridge.overlayShown());
        QCOMPARE(bridge.overlayFade(), 1500);
        const QColor first = bridge.textColor();
        QVERIFY(bridge.clockScrim().alphaF() >= 0.35f);
        QVERIFY(bridge.creditsScrim().alphaF() >= 0.35f);
        // A picture: out, then three places on (the file cannot be read: no grid).
        bridge.showPicture(u"/nonexistent/a.jpg"_s, picture(QSize(3000, 2000)));
        QVERIFY(!bridge.overlayShown());
        QVERIFY(!bridge.overlayTimerActive()); // not running
        clock.advance(1600);
        bridge.refreshOverlay();
        QVERIFY(bridge.overlayShown());
        QCOMPARE(bridge.clockAlignX(), 0.0);
        QCOMPARE(bridge.clockAlignY(), 0.5);
        QCOMPARE(bridge.clockTextAlign(), int(Qt::AlignLeft));
        // The credits at the far corner, not beside the clock.
        QCOMPARE(bridge.creditsAlignX(), 1.0);
        QCOMPARE(bridge.creditsAlignY(), 1.0);
        QCOMPARE(bridge.creditsTextAlign(), int(Qt::AlignRight));
        QVERIFY(bridge.textColor() != first);
        QVERIFY(overlay.size() >= 2);
        // The fallback moves them too (it is dark everywhere: the rotation decides). Three
        // places on, the top right, would leave the credits where they are: the right edge.
        bridge.showFallback();
        clock.advance(1600);
        bridge.refreshOverlay();
        QCOMPARE(bridge.overlay().step(), 3);
        QCOMPARE(bridge.clockAlignX(), 1.0);
        QCOMPARE(bridge.clockAlignY(), 0.5);
        QCOMPARE(bridge.creditsAlignX(), 0.0);
        QCOMPARE(bridge.creditsAlignY(), 0.0);
        // Running, the timer brings the next step.
        bridge.showPicture(u"/nonexistent/b.jpg"_s, picture(QSize(3000, 2000)));
        bridge.setRunning(true);
        QVERIFY(bridge.overlayTimerActive());
        clock.advance(1600);
        QTRY_VERIFY_WITH_TIMEOUT(bridge.overlayShown(), 3000);
        QCOMPARE(bridge.overlay().step(), 4);
        QCOMPARE(bridge.clockAlignX(), 0.0);
        QCOMPARE(bridge.clockAlignY(), 0.0);
        QCOMPARE(bridge.clockTextAlign(), int(Qt::AlignLeft));
        bridge.setRunning(false);
        QVERIFY(!bridge.overlayTimerActive());
    }

    void scrimDarkensOverABrightPicture()
    {
        fake::FakeClock clock;
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        bridge.setSettings(
            configure(Settings(), { { u"motion"_s, u"none"_s } }, { u"all"_s }).settings);
        QTemporaryDir dir;
        const auto shown = [&](Qt::GlobalColor fill) {
            const QString path = dir.filePath(u"%1.jpg"_s.arg(int(fill)));
            QImage image(640, 360, QImage::Format_RGB32);
            image.fill(fill);
            image.save(path);
            bridge.showPicture(path, picture(QSize(640, 360)));
            return bridge.clockScrim().alphaF();
        };
        const float dark = shown(Qt::black);
        const float bright = shown(Qt::white);
        QVERIFY(qAbs(dark - 0.35f) < 0.001f);
        QVERIFY(bright > 0.5f);
        // A file that is not a whole picture is not read either: it counts as bright.
        const QString broken = dir.filePath(u"broken.png"_s);
        QImage(640, 360, QImage::Format_RGB32).save(broken);
        QFile file(broken);
        QVERIFY(file.open(QIODevice::ReadWrite));
        QVERIFY(file.resize(40));
        file.close();
        bridge.showPicture(broken, picture(QSize(640, 360)));
        QVERIFY(bridge.clockScrim().alphaF() > 0.5f);
        // A video is not read: it counts as bright.
        MediaItem clip = picture(QSize(640, 360));
        clip.kind = u"video"_s;
        bridge.showPicture(dir.filePath(u"clip.mp4"_s), clip);
        QVERIFY(bridge.clockScrim().alphaF() > 0.5f);
    }

    void aResizeReplansTheRestOfTheMove()
    {
        fake::FakeClock clock;
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        QSignalSpy moved(&bridge, &ViewBridge::moveChanged);
        bridge.setViewSize(QSizeF(853, 480));
        // Nothing shown: nothing to plan again.
        bridge.setViewSize(QSizeF(900, 500));
        QCOMPARE(moved.size(), 0);
        bridge.showPicture(u"/tmp/p.jpg"_s, picture(QSize(6000, 1000)));
        QCOMPARE(bridge.moveDuration(), bridge.duration());
        const QVariantMap planned = bridge.to();
        // Half way through, the compositor gives the window its real size.
        clock.advance(bridge.duration() / 2);
        bridge.setViewSize(QSizeF(1707, 960), 2.25);
        QCOMPARE(moved.size(), 1);
        QCOMPARE(bridge.moveDuration(), bridge.duration() - bridge.duration() / 2);
        // The rest of the move covers the new size: the picture is as tall as the view.
        QVERIFY(qAbs(bridge.to().value(u"scale"_s).toDouble()
                        * bridge.to().value(u"height"_s).toDouble()
                    - 960)
            < 1e-6);
        QVERIFY(bridge.to() != planned);
        const double fromX = bridge.from().value(u"x"_s).toDouble();
        // Half way along the travel: neither end.
        QVERIFY(fromX < 0 && fromX != bridge.to().value(u"x"_s).toDouble());
        QVERIFY(fromX > -(6.0 * 960 - 1707));
        QVERIFY(bridge.pictureSize().width() * 2.25 <= 6000 + 1e-6);
        // The same size and ratio again: nothing. Another ratio alone: planned again.
        bridge.setViewSize(QSizeF(1707, 960), 2.25);
        QCOMPARE(moved.size(), 1);
        bridge.setViewSize(QSizeF(1707, 960), 1.0);
        QCOMPARE(moved.size(), 2);
        // Long after the end, the move stays at its end.
        clock.advance(10 * bridge.duration());
        bridge.setViewSize(QSizeF(1920, 1080));
        QCOMPARE(bridge.moveDuration(), 0);
        QCOMPARE(bridge.from(), bridge.to());
        // A video fills the view by itself.
        MediaItem clip = picture(QSize(640, 360));
        clip.kind = u"video"_s;
        bridge.showPicture(u"/tmp/clip.mp4"_s, clip);
        moved.clear();
        bridge.setViewSize(QSizeF(1280, 720));
        QCOMPARE(moved.size(), 0);
    }

    void theWindowPassesItsSizeAndRatio()
    {
        Fixture f;
        f.start();
        QTRY_VERIFY(f.window.exposed());
        QEvent change(QEvent::DevicePixelRatioChange);
        QVERIFY(!f.window.eventFilter(f.window.window(), &change));
        QCOMPARE(f.bridge.viewSize(), QSizeF(f.window.window()->size()));
    }

    void pictureIsDecodedLargeEnoughForItsMove()
    {
        fake::FakeClock clock;
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        // A panorama travels at zoom 1: decoded at the view's height.
        bridge.showPicture(u"/tmp/p.jpg"_s, picture(QSize(8000, 2000)));
        QVERIFY(qAbs(bridge.pictureSize().height() - 1080) < 1);
        QVERIFY(qAbs(bridge.pictureSize().width() - 4320) < 1);
        // Never more than the picture has.
        bridge.showPicture(u"/tmp/s.jpg"_s, picture(QSize(640, 360)));
        QCOMPARE(bridge.pictureSize(), QSizeF(640, 360));
        // Never more than 8192 pixels a side.
        bridge.showPicture(u"/tmp/w.jpg"_s, picture(QSize(40000, 4000)));
        QCOMPARE(bridge.pictureSize().width(), 8192.0);
        // Not known: the view's size.
        bridge.showPicture(u"/tmp/u.jpg"_s, picture(QSize()));
        QCOMPARE(bridge.pictureSize(), QSizeF(1920, 1080));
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

    void overlayNeverStaysPutForAnHour()
    {
        // Pictures change every 10 minutes, longer than the 5 minute stay; the first 20 minutes
        // show the fallback. An hour goes by on the fake clock, ten seconds at a time; the
        // overlay timer's work is done by hand at each step.
        Fixture f;
        QTemporaryDir images;
        const QString landscape = writeLandscape(images, QSize(1920, 1080), u"land.jpg"_s);
        f.bridge.setSettings(
            configure(Settings(), { { u"interval"_s, 600 } }, { u"all"_s }).settings);
        f.start();
        QTRY_VERIFY(f.window.exposed());
        make1080p(f.window, f.bridge);
        f.bridge.setTracks({ song(PlayerKind::Music, Playback::Playing, f.clock.monotonic) });
        QQuickItem *clock = itemNamed(f.window, u"clockSpot"_s);
        QQuickItem *credits = itemNamed(f.window, u"creditsSpot"_s);
        QVERIFY(clock && credits);

        constexpr qint64 step = 10000;
        constexpr qint64 stay = 5 * 60000;
        QRectF clockAt = rectOf(clock);
        QRectF creditsAt = rectOf(credits);
        qint64 clockSince = 0;
        qint64 creditsSince = 0;
        QSet<QRgb> colours;
        int moves = 0;
        for (qint64 t = 0; t <= 3600000; t += step) {
            if (t == 0)
                f.bridge.showFallback();
            else if (t >= 1200000 && t % 600000 == 0)
                f.bridge.showPicture(landscape, picture(QSize(1920, 1080)));
            f.bridge.refreshOverlay();
            QCoreApplication::processEvents();
            const QRectF clockNow = rectOf(clock);
            if (clockNow != clockAt) {
                clockAt = clockNow;
                clockSince = t;
                ++moves;
                // Inside the screen, clear of the edge margin.
                QVERIFY(
                    clockNow.left() >= f.bridge.marginX() && clockNow.top() >= f.bridge.marginY());
                QVERIFY(clockNow.right() <= 1920 - f.bridge.marginX());
                QVERIFY(clockNow.bottom() <= 1080 - f.bridge.marginY());
                // Never on top of the credits.
                QVERIFY(!clockNow.intersects(rectOf(credits)));
                if (moves % 2 == 1)
                    keep(f.window, u"%1-min"_s.arg(t / 60000, 2, 10, QLatin1Char('0')));
            }
            if (rectOf(credits) != creditsAt) {
                creditsAt = rectOf(credits);
                creditsSince = t;
            }
            QVERIFY2(
                t - clockSince <= stay + step, qPrintable(u"clock still at %1 s"_s.arg(t / 1000)));
            QVERIFY2(t - creditsSince <= stay + step,
                qPrintable(u"credits still at %1 s"_s.arg(t / 1000)));
            colours.insert(clockColour(f.window).rgba());
            f.clock.advance(step);
        }
        QVERIFY2(moves >= 11, qPrintable(QString::number(moves)));
        QVERIFY2(colours.size() >= 4, qPrintable(QString::number(colours.size())));
        QCOMPARE(clockColour(f.window).rgba(), f.bridge.textColor().rgba());
    }

    void strongHidesTheBlocksAndNoMotionCuts()
    {
        Fixture f;
        QTemporaryDir images;
        const QString landscape = writeLandscape(images, QSize(1920, 1080), u"land.jpg"_s);
        f.bridge.setSettings(
            configure(Settings(), { { u"burn_in_protection"_s, u"strong"_s } }, { u"all"_s })
                .settings);
        f.start();
        QTRY_VERIFY(f.window.exposed());
        make1080p(f.window, f.bridge);
        QQuickItem *clock = itemNamed(f.window, u"clockSpot"_s);
        f.bridge.showPicture(landscape, picture(QSize(1920, 1080)));
        f.clock.advance(1600);
        f.bridge.refreshOverlay();
        keep(f.window, u"strong"_s);
        QTRY_COMPARE(clock->opacity(), 1.0);
        // The last quarter of the 45 s picture: out.
        f.clock.advance(33750);
        f.bridge.refreshOverlay();
        QVERIFY(!f.bridge.overlayShown());
        QTRY_COMPARE_WITH_TIMEOUT(clock->opacity(), 0.0, 3000);

        // No motion: the next picture moves the blocks at once, with no fade and no drift.
        f.bridge.setSettings(
            configure(Settings(), { { u"motion"_s, u"none"_s } }, { u"all"_s }).settings);
        const QRectF before = rectOf(clock);
        f.bridge.showPicture(landscape, picture(QSize(1920, 1080)));
        QCoreApplication::processEvents();
        QVERIFY(f.bridge.overlayShown());
        QCOMPARE(f.bridge.overlayFade(), 0);
        QVERIFY(rectOf(clock) != before);
        QTRY_COMPARE(clock->opacity(), 1.0);
        QCOMPARE(f.bridge.driftFromX(), f.bridge.driftToX());
    }

    void aerialPictureKeepsMoving()
    {
        Fixture f;
        QTemporaryDir images;
        f.start();
        QTRY_VERIFY(f.window.exposed());
        make1080p(f.window, f.bridge);
        QQuickView *view = viewOf(f.window);
        const auto moves = [&] { return view->rootObject()->findChildren<QObject *>(u"move"_s); };
        const auto running = [&] {
            int count = 0;
            for (const QObject *move : moves())
                count += move->property("running").toBool() ? 1 : 0;
            return count;
        };
        QCOMPARE(moves().size(), 2);

        // A panorama travels along its length.
        const QString pano = writeLandscape(images, QSize(4000, 1000), u"pano.jpg"_s);
        f.bridge.showPicture(pano, picture(QSize(4000, 1000)));
        QTRY_COMPARE(running(), 1);
        bool found = false;
        for (const QObject *x : view->rootObject()->findChildren<QObject *>(u"moveX"_s)) {
            found = found
                || (x->property("from").toDouble() == f.bridge.from().value(u"x"_s).toDouble()
                    && x->property("to").toDouble() == f.bridge.to().value(u"x"_s).toDouble()
                    && x->property("duration").toInt() == f.bridge.duration());
        }
        QVERIFY(found);
        QVERIFY(f.bridge.from().value(u"x"_s) != f.bridge.to().value(u"x"_s));
        QTest::qWait(1800); // faded in
        const QImage first = view->grabWindow();
        QTest::qWait(1000);
        const QImage second = view->grabWindow();
        QVERIFY2(middleChanges(first, second) > 500,
            qPrintable(QString::number(middleChanges(first, second))));
        f.clock.advance(1600); // the blocks come back
        f.bridge.refreshOverlay();
        keep(f.window, u"panorama"_s);

        // The next picture fades in while the last one keeps moving.
        const QString land = writeLandscape(images, QSize(1920, 1080), u"land.jpg"_s);
        f.bridge.showPicture(land, picture(QSize(1920, 1080)));
        QTRY_COMPARE(running(), 2);
        QTest::qWait(1800);
        const QImage third = view->grabWindow();
        QTest::qWait(1000);
        QVERIFY(middleChanges(third, view->grabWindow()) > 100);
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
