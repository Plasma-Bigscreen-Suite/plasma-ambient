// The aerial travel covers the whole screen at every moment, on a high-density screen
// (device pixel ratio 2.25, as on a 4K television at 225 %), for very wide, very tall and tiny
// pictures. Frames are rendered at the start, the middle and the end of the travel and read back:
// no pixel of the black background may show along the edges or in the centre.
#include "ambientwindow.h"
#include "controller.h"
#include "fakeclock.h"
#include "nowplaying.h"
#include "settingsstore.h"
#include "testrandom.h"
#include "viewbridge.h"

#include <QGuiApplication>
#include <QPainter>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

// Bright stripes with no dark pixel anywhere, so a black pixel can only be the background.
QString writePicture(const QTemporaryDir &dir, QSize size)
{
    const QString path = dir.filePath(u"%1x%2.png"_s.arg(size.width()).arg(size.height()));
    QImage image(size, QImage::Format_RGB32);
    QPainter painter(&image);
    for (int band = 0; band < 16; ++band) {
        const QColor colour = QColor::fromHsv(band * 22, 120, 230);
        painter.fillRect(
            QRectF(0, size.height() * band / 16.0, size.width(), size.height() / 16.0 + 1), colour);
    }
    for (int x = 0; x < size.width(); x += std::max(4, size.width() / 40))
        painter.fillRect(
            QRect(x, 0, std::max(1, size.width() / 200), size.height()), QColor(250, 250, 250));
    painter.end();
    image.save(path);
    return path;
}

// The background pixels along all four edges and in the centre of a frame.
int backgroundPixels(const QImage &frame)
{
    int found = 0;
    const auto check = [&](int x, int y) {
        const QRgb pixel = frame.pixel(x, y);
        if (qRed(pixel) < 24 && qGreen(pixel) < 24 && qBlue(pixel) < 24)
            ++found;
    };
    const int w = frame.width();
    const int h = frame.height();
    for (int x = 0; x < w; x += 3) {
        check(x, 0);
        check(x, h - 1);
        check(x, h / 2);
    }
    for (int y = 0; y < h; y += 3) {
        check(0, y);
        check(w - 1, y);
        check(w / 2, y);
    }
    return found;
}

void keep(const QImage &frame, const QString &name)
{
    const QString directory = qEnvironmentVariable("AMBIENT_SCREENSHOTS");
    if (!directory.isEmpty())
        QVERIFY2(frame.save(directory + u"/cover-"_s + name + u".png"_s), qPrintable(directory));
}

QQuickItem *itemNamed(QQuickView *view, const QString &name)
{
    return view->rootObject()->findChild<QQuickItem *>(name);
}

QRectF rectOf(const QQuickItem *item)
{
    return QRectF(item->position(), item->size());
}

} // namespace

class TestAerialCover : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void everyFrameCoversTheScreen_data()
    {
        QTest::addColumn<QSize>("size");
        QTest::newRow("panorama 6:1") << QSize(6000, 1000);
        QTest::newRow("tall 1:4") << QSize(500, 2000);
        QTest::newRow("small") << QSize(160, 90);
    }

    void everyFrameCoversTheScreen()
    {
        QFETCH(QSize, size);
        QCOMPARE(qApp->devicePixelRatio(), 2.25);
        QTemporaryDir temp;
        SettingsStore store { temp.path() };
        Controller controller { store, u"1.0.0"_s };
        fake::FakeClock clock;
        ViewBridge bridge { clock, ambient::test::fixed(0) };
        AmbientWindow window { controller, bridge };
        // The shortest interval: the travel takes 6.5 s.
        bridge.setSettings(configure(Settings(),
            { { u"interval"_s, 5 }, { u"show_clock"_s, false }, { u"show_date"_s, false } },
            { u"all"_s })
                .settings);
        controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
        QTRY_VERIFY(window.exposed());
        auto *view = qobject_cast<QQuickView *>(window.window());
        // The first picture comes before the compositor has given the window its full size, as
        // on the television: the travel must follow the size that arrives.
        MediaItem item;
        item.key = u"commons-1"_s;
        item.size = size;
        bridge.showPicture(writePicture(temp, size), item);
        view->setWindowStates(Qt::WindowNoState);
        view->setGeometry(0, 0, 1707, 960); // 3840x2160 device pixels
        QTRY_COMPARE(bridge.viewSize(), QSizeF(1707, 960));
        const QString name = u"%1x%2"_s.arg(size.width()).arg(size.height());
        // Faded in: the start of the travel; then its middle and its end.
        const QList<int> waits { 1700, 1600, 3600 };
        const QStringList moments { u"start"_s, u"middle"_s, u"end"_s };
        for (qsizetype i = 0; i < waits.size(); ++i) {
            QTest::qWait(waits[i]);
            const QImage frame = view->grabWindow();
            QCOMPARE(frame.height(), 2160);
            keep(frame, name + u"-"_s + moments[i]);
            QVERIFY2(backgroundPixels(frame) == 0,
                qPrintable(u"%1 at the %2: %3 background pixels"_s.arg(name, moments[i])
                        .arg(backgroundPixels(frame))));
        }
    }

    // The window changes shape half way through the travel: the rest of it still covers.
    void aResizeDuringTheTravelStillCovers()
    {
        QTemporaryDir temp;
        SettingsStore store { temp.path() };
        Controller controller { store, u"1.0.0"_s };
        fake::FakeClock clock;
        ViewBridge bridge { clock, ambient::test::fixed(0) };
        AmbientWindow window { controller, bridge };
        bridge.setSettings(configure(Settings(),
            { { u"interval"_s, 5 }, { u"show_clock"_s, false }, { u"show_date"_s, false } },
            { u"all"_s })
                .settings);
        controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
        QTRY_VERIFY(window.exposed());
        auto *view = qobject_cast<QQuickView *>(window.window());
        view->setWindowStates(Qt::WindowNoState);
        view->setGeometry(0, 0, 1707, 960);
        QTRY_COMPARE(bridge.viewSize(), QSizeF(1707, 960));
        MediaItem item;
        item.key = u"commons-1"_s;
        item.size = QSize(6000, 1000);
        bridge.showPicture(writePicture(temp, item.size), item);
        QTest::qWait(2500);
        clock.advance(2500);
        // Taller than wide now: the panorama has to grow to cover it.
        view->setGeometry(0, 0, 960, 1707);
        QTRY_COMPARE(bridge.viewSize(), QSizeF(960, 1707));
        for (const int wait : { 300, 3500 }) {
            QTest::qWait(wait);
            const QImage frame = view->grabWindow();
            QCOMPARE(frame.width(), 2160);
            keep(frame, u"resized-"_s + QString::number(wait));
            QVERIFY2(
                backgroundPixels(frame) == 0, qPrintable(QString::number(backgroundPixels(frame))));
        }
    }

    // At the television's size and density the clock block, with a long song line, and the
    // credits stay inside the screen, never overlap, and the times never get wider than the block.
    void blocksStayApartAtTheTelevisionSize()
    {
        QTemporaryDir temp;
        SettingsStore store { temp.path() };
        Controller controller { store, u"1.0.0"_s };
        fake::FakeClock clock;
        ViewBridge bridge { clock, ambient::test::fixed(0.5) };
        AmbientWindow window { controller, bridge };
        bridge.setSettings(
            configure(Settings(), { { u"interval"_s, 600 } }, { u"all"_s }).settings);
        controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
        QTRY_VERIFY(window.exposed());
        auto *view = qobject_cast<QQuickView *>(window.window());
        view->setWindowStates(Qt::WindowNoState);
        view->setGeometry(0, 0, 1707, 960);
        QTRY_COMPARE(bridge.viewSize(), QSizeF(1707, 960));
        MediaItem item;
        item.key = u"commons-1"_s;
        item.title = u"A very long title of a picture of a lake with mountains behind it at dawn"_s;
        item.region = u"Slovenia"_s;
        item.attribution = u"Jane Doe · CC BY-SA 4.0 · Wikimedia Commons"_s;
        item.size = QSize(1920, 1080);
        bridge.showPicture(writePicture(temp, item.size), item);
        Track track;
        track.busName = u"org.mpris.MediaPlayer2.sendspin"_s;
        track.kind = PlayerKind::Music;
        track.title = u"A song with a title long enough to need eliding on any screen at all"_s;
        track.artists = { u"An orchestra with a long name"_s, u"A conductor"_s };
        track.sample.status = Playback::Playing;
        track.sample.positionUs = 23'400'000;
        track.sample.lengthUs = 5'000'000'000;
        track.sample.sampledAtMs = clock.monotonic;
        bridge.setTracks({ track });

        QQuickItem *clockSpot = itemNamed(view, u"clockSpot"_s);
        QQuickItem *credits = itemNamed(view, u"creditsSpot"_s);
        QQuickItem *times = itemNamed(view, u"songTimes"_s);
        QVERIFY(clockSpot && credits && times);
        QTRY_COMPARE(times->property("text").toString(), u"0:23 / 1:23:20"_s);
        const QRectF screen(0, 0, 1707, 960);
        QList<QRectF> places;
        for (qint64 t = 0; t <= 3600000; t += 10000) {
            if (t > 0 && t % 600000 == 0)
                bridge.showPicture(writePicture(temp, item.size), item);
            bridge.refreshOverlay();
            QCoreApplication::processEvents();
            const QRectF clockAt = rectOf(clockSpot);
            const QRectF creditsAt = rectOf(credits);
            const QRectF place(clockAt.topLeft(), creditsAt.topLeft());
            if (!places.contains(place))
                places.append(place);
            QVERIFY2(screen.contains(clockAt) && screen.contains(creditsAt),
                qPrintable(u"at %1 s"_s.arg(t / 1000)));
            QVERIFY2(!clockAt.intersects(creditsAt), qPrintable(u"at %1 s"_s.arg(t / 1000)));
            QVERIFY(clockAt.width() <= screen.width() / 2);
            QVERIFY(times->width() <= times->parentItem()->width());
            clock.advance(10000);
        }
        // The blocks did move about.
        QVERIFY2(places.size() >= 2, qPrintable(QString::number(places.size())));
        QTRY_COMPARE_WITH_TIMEOUT(clockSpot->opacity(), 1.0, 5000);
        QTest::qWait(1700);
        keep(view->grabWindow(), u"scene"_s);
    }
};

int main(int argc, char *argv[])
{
    qputenv("QT_SCALE_FACTOR", "2.25");
    QGuiApplication app(argc, argv);
    TestAerialCover test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "test_aerialcover.moc"
