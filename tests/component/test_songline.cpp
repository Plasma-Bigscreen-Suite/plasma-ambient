// The song line with a real MPRIS watcher and a fake player on a private bus that sends its
// position and length as fractional numbers, as some players do: the view shows whole seconds,
// hides the times when the length is unknown, and the times line never gets wider than its block.
#include "ambientwindow.h"
#include "controller.h"
#include "fakeclock.h"
#include "fakemprisplayer.h"
#include "mpriswatcher.h"
#include "settingsstore.h"
#include "testrandom.h"
#include "viewbridge.h"

#include <QDBusConnection>
#include <QQuickItem>
#include <QQuickView>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

struct Fixture {
    QTemporaryDir temp;
    SettingsStore store { temp.path() };
    Controller controller { store, u"1.0.0"_s };
    fake::FakeClock clock;
    ViewBridge bridge { clock, ambient::test::fixed(0.5) };
    AmbientWindow window { controller, bridge };
    MprisWatcher watcher { QDBusConnection::sessionBus(), clock };
    fake::FakeMprisPlayer player { u"sendspin"_s };

    Fixture()
    {
        watcher.setMusicPlayers({ u"sendspin"_s });
        QObject::connect(&watcher, &MprisWatcher::changed, &bridge,
            [this] { bridge.setTracks(watcher.tracks()); });
    }

    QQuickItem *item(const QString &name) const
    {
        return qobject_cast<QQuickView *>(window.window())
            ->rootObject()
            ->findChild<QQuickItem *>(name);
    }
};

} // namespace

class TestSongLine : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void fractionalPositionsShowWholeSeconds()
    {
        Fixture f;
        f.player.status = u"Playing"_s;
        f.player.title = u"Come My Way"_s;
        f.player.artists = { u"Roger Sanchez"_s };
        f.player.positionValue = 23'400'000.75;
        f.player.lengthValue = 199'000'000.5;
        QVERIFY(f.player.publish());
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
        QTRY_VERIFY(f.window.exposed());
        QTRY_COMPARE(f.bridge.song(), u"Come My Way — Roger Sanchez"_s);
        QCOMPARE(f.bridge.songElapsed(), u"0:23"_s);
        QCOMPARE(f.bridge.songLength(), u"3:19"_s);

        QQuickItem *times = f.item(u"songTimes"_s);
        QVERIFY(times);
        QTRY_COMPARE(times->property("text").toString(), u"0:23 / 3:19"_s);
        QVERIFY(times->isVisible());
        QVERIFY(times->width() <= times->parentItem()->width());
        QVERIFY(!times->property("truncated").toBool());

        // A length far beyond any song: capped, and the line still fits its block.
        f.player.lengthValue = 9.0e18;
        f.player.setTrack(u"Come My Way"_s, { u"Roger Sanchez"_s }, 0);
        QTRY_COMPARE(f.bridge.songLength(), u"99:59:59"_s);
        QTRY_VERIFY(times->width() <= times->parentItem()->width());
        static const QRegularExpression shape(
            u"^\\d{1,2}(:\\d{2}){1,2} / \\d{1,2}(:\\d{2}){1,2}$"_s);
        QVERIFY2(shape.match(times->property("text").toString()).hasMatch(),
            qPrintable(times->property("text").toString()));

        // No length: no times at all.
        f.player.lengthValue = QVariant();
        f.player.setTrack(u"Come My Way"_s, { u"Roger Sanchez"_s }, 0);
        QTRY_COMPARE(f.bridge.songLength(), QString());
        QTRY_VERIFY(!times->isVisible());
    }
};

QTEST_MAIN(TestSongLine)
#include "test_songline.moc"
