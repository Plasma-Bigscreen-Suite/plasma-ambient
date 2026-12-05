#include "fakeclock.h"
#include "fakemprisplayer.h"
#include "mpriswatcher.h"
#include "nowplaying.h"

#include <QSignalSpy>
#include <QtTest>

using namespace ambient;

namespace {

const QStringList kMusic { QStringLiteral("sendspin"), QStringLiteral("spotify") };

const PlayerSnapshot *find(const QList<PlayerSnapshot> &players, const QString &suffix)
{
    for (const PlayerSnapshot &player : players) {
        if (player.busName == QStringLiteral("org.mpris.MediaPlayer2.") + suffix)
            return &player;
    }
    return nullptr;
}

} // namespace

class TestMprisWatcher : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void findsExistingAndNewPlayers()
    {
        fake::FakeClock clock;
        fake::FakeMprisPlayer existing(QStringLiteral("sendspin"));
        existing.status = QStringLiteral("Playing");
        QVERIFY(existing.publish());
        MprisWatcher watcher(QDBusConnection::sessionBus(), clock);
        QTRY_COMPARE(watcher.snapshots().size(), 1);
        QTRY_COMPARE(watcher.snapshots().first().status, Playback::Playing);
        fake::FakeMprisPlayer added(QStringLiteral("chromium.instance42"));
        QVERIFY(added.publish());
        QTRY_COMPARE(watcher.snapshots().size(), 2);
        // A name that is not a player is not followed.
        QDBusConnection other
            = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("other"));
        QVERIFY(other.registerService(QStringLiteral("org.example.NotAPlayer")));
        QTest::qWait(100);
        QCOMPARE(watcher.snapshots().size(), 2);
        QDBusConnection::disconnectFromBus(QStringLiteral("other"));
    }

    void classifiesSendspinAsMusicAndChromiumAsVideo()
    {
        fake::FakeClock clock;
        fake::FakeMprisPlayer sendspin(QStringLiteral("sendspin"));
        fake::FakeMprisPlayer chromium(QStringLiteral("chromium.instance42"));
        QVERIFY(sendspin.publish());
        QVERIFY(chromium.publish());
        MprisWatcher watcher(QDBusConnection::sessionBus(), clock);
        watcher.setMusicPlayers(kMusic);
        QTRY_COMPARE(watcher.snapshots().size(), 2);
        QCOMPARE(find(watcher.snapshots(), QStringLiteral("sendspin"))->kind, PlayerKind::Music);
        QCOMPARE(find(watcher.snapshots(), QStringLiteral("chromium.instance42"))->kind,
            PlayerKind::Video);
        // A new list classifies the known players again.
        watcher.setMusicPlayers({ });
        QCOMPARE(find(watcher.snapshots(), QStringLiteral("sendspin"))->kind, PlayerKind::Video);
    }

    void pausedSinceIsTracked()
    {
        fake::FakeClock clock;
        fake::FakeMprisPlayer video(QStringLiteral("vlc"));
        video.status = QStringLiteral("Playing");
        QVERIFY(video.publish());
        MprisWatcher watcher(QDBusConnection::sessionBus(), clock);
        QTRY_COMPARE(watcher.snapshots().size(), 1);
        QTRY_COMPARE(watcher.snapshots().first().status, Playback::Playing);
        QCOMPARE(watcher.snapshots().first().pausedForSeconds, 0);
        video.setStatus(QStringLiteral("Paused"));
        QTRY_COMPARE(watcher.snapshots().first().status, Playback::Paused);
        clock.advance(42000);
        QCOMPARE(watcher.snapshots().first().pausedForSeconds, 42);
        // Still paused when re-read: the pause keeps its start.
        video.setStatus(QStringLiteral("Paused"));
        QTest::qWait(100);
        QCOMPARE(watcher.snapshots().first().pausedForSeconds, 42);
    }

    void positionIsSampledOnPropertiesChangedAndSeeked()
    {
        fake::FakeClock clock;
        fake::FakeMprisPlayer sendspin(QStringLiteral("sendspin"));
        sendspin.status = QStringLiteral("Paused");
        sendspin.title = QStringLiteral("Song");
        sendspin.artists = { QStringLiteral("A"), QStringLiteral("B") };
        sendspin.lengthUs = 180000000;
        sendspin.positionUs = 10000000;
        QVERIFY(sendspin.publish());
        MprisWatcher watcher(QDBusConnection::sessionBus(), clock);
        QTRY_COMPARE(watcher.tracks().size(), 1);
        QTRY_COMPARE(watcher.tracks().first().title, QStringLiteral("Song"));
        Track track = watcher.tracks().first();
        QCOMPARE(track.artists, QStringList({ QStringLiteral("A"), QStringLiteral("B") }));
        QCOMPARE(track.sample.lengthUs, 180000000);
        QCOMPARE(track.sample.positionUs, 10000000);
        QCOMPARE(track.sample.sampledAtMs, clock.monotonic);

        // Playing, with no Position in the signal: the watcher reads it again.
        clock.advance(5000);
        const int reads = sendspin.getAlls;
        sendspin.positionUs = 11000000;
        sendspin.setStatus(QStringLiteral("Playing"));
        QTRY_VERIFY(sendspin.getAlls > reads);
        QTRY_COMPARE(watcher.tracks().first().sample.positionUs, 11000000);
        QCOMPARE(watcher.tracks().first().sample.status, Playback::Playing);
        QCOMPARE(watcher.tracks().first().sample.sampledAtMs, clock.monotonic);

        // Seeked carries the position.
        clock.advance(1000);
        sendspin.seek(90000000);
        QTRY_COMPARE(watcher.tracks().first().sample.positionUs, 90000000);
        QCOMPARE(watcher.tracks().first().sample.sampledAtMs, clock.monotonic);

        // A new track and rate.
        sendspin.rate = 2.0;
        sendspin.setTrack(QStringLiteral("Next"), { QStringLiteral("C") }, 60000000);
        QTRY_COMPARE(watcher.tracks().first().title, QStringLiteral("Next"));
        QTRY_COMPARE(watcher.tracks().first().sample.rate, 2.0);

        // Signals for other interfaces, and Seeked without a position, change nothing.
        QSignalSpy changed(&watcher, &MprisWatcher::changed);
        sendspin.announceOtherInterface();
        sendspin.seekWithoutPosition();
        QTest::qWait(100);
        QCOMPARE(changed.size(), 0);
    }

    void stoppedSendspinShowsNoSong()
    {
        fake::FakeClock clock;
        fake::FakeMprisPlayer sendspin(QStringLiteral("sendspin"));
        sendspin.status = QStringLiteral("Playing");
        sendspin.title = QStringLiteral("Song");
        QVERIFY(sendspin.publish());
        MprisWatcher watcher(QDBusConnection::sessionBus(), clock);
        watcher.setMusicPlayers(kMusic);
        QTRY_VERIFY(nowPlaying(watcher.tracks()) != nullptr);
        QCOMPARE(nowPlaying(watcher.tracks())->title, QStringLiteral("Song"));
        sendspin.setStatus(QStringLiteral("Stopped"));
        QTRY_VERIFY(nowPlaying(watcher.tracks()) == nullptr);
    }

    void tracksAreInTheOrderTheyStarted()
    {
        fake::FakeClock clock;
        fake::FakeMprisPlayer first(QStringLiteral("spotify"));
        fake::FakeMprisPlayer second(QStringLiteral("sendspin"));
        QVERIFY(first.publish());
        QVERIFY(second.publish());
        MprisWatcher watcher(QDBusConnection::sessionBus(), clock);
        watcher.setMusicPlayers(kMusic);
        QTRY_COMPARE(watcher.tracks().size(), 2);
        first.setStatus(QStringLiteral("Playing"));
        QTRY_COMPARE(watcher.tracks().last().sample.status, Playback::Playing);
        clock.advance(1000);
        second.setStatus(QStringLiteral("Playing"));
        QTRY_COMPARE(watcher.tracks().first().sample.status, Playback::Playing);
        QTRY_COMPARE(
            watcher.tracks().last().busName, QStringLiteral("org.mpris.MediaPlayer2.sendspin"));
        QCOMPARE(
            watcher.tracks().first().busName, QStringLiteral("org.mpris.MediaPlayer2.spotify"));
    }

    void playerGoneIsRemoved()
    {
        fake::FakeClock clock;
        fake::FakeMprisPlayer video(QStringLiteral("vlc"));
        QVERIFY(video.publish());
        MprisWatcher watcher(QDBusConnection::sessionBus(), clock);
        QTRY_COMPARE(watcher.snapshots().size(), 1);
        QSignalSpy changed(&watcher, &MprisWatcher::changed);
        video.unpublish();
        QTRY_COMPARE(watcher.snapshots().size(), 0);
        QVERIFY(changed.size() >= 1);
        // A restarted player is found again.
        QVERIFY(video.publish());
        QTRY_COMPARE(watcher.snapshots().size(), 1);
    }

    void answerAfterThePlayerLeftIsDropped()
    {
        fake::FakeClock clock;
        fake::FakeMprisPlayer video(QStringLiteral("vlc"));
        video.holdReplies = true;
        video.status = QStringLiteral("Playing");
        QVERIFY(video.publish());
        MprisWatcher watcher(QDBusConnection::sessionBus(), clock);
        QTRY_COMPARE(video.getAlls, 1);
        QCOMPARE(watcher.snapshots().size(), 1);
        video.releaseName();
        QTRY_COMPARE(watcher.snapshots().size(), 0);
        QSignalSpy changed(&watcher, &MprisWatcher::changed);
        video.sendHeldReplies();
        QTest::qWait(100);
        QCOMPARE(changed.size(), 0);
        QVERIFY(watcher.snapshots().isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestMprisWatcher)
#include "test_mpriswatcher.moc"
