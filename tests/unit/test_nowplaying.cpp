#include "nowplaying.h"

#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

class TestNowPlaying : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void extrapolatesWhilePlaying()
    {
        const PlaybackSample sample { Playback::Playing, 10'000'000, 60'000'000, 1.0, 1000 };
        QCOMPARE(positionAt(sample, 1000), 10'000'000);
        QCOMPARE(positionAt(sample, 3500), 12'500'000);
        QCOMPARE(positionAt(sample, 500), 10'000'000); // a clock that went back adds nothing
        QCOMPARE(positionAt(sample, 1'000'000), 60'000'000); // never past the end
    }

    void honoursTheRate()
    {
        const PlaybackSample sample { Playback::Playing, 0, 0, 2.0, 0 };
        QCOMPARE(positionAt(sample, 1000), 2'000'000); // unknown length: no clamp
    }

    void pausedAndStoppedHoldThePosition()
    {
        PlaybackSample sample { Playback::Paused, 5'000'000, 0, 1.0, 0 };
        QCOMPARE(positionAt(sample, 99'000), 5'000'000);
        sample.status = Playback::Stopped;
        sample.positionUs = -4;
        QCOMPARE(positionAt(sample, 99'000), 0);
    }

    void showsTheLatestPlayingMusicPlayer()
    {
        QList<Track> tracks;
        QCOMPARE(nowPlaying(tracks), nullptr);
        Track video { u"chromium"_s, PlayerKind::Video, u"clip"_s, { }, { } };
        video.sample.status = Playback::Playing;
        Track first { u"a"_s, PlayerKind::Music, u"one"_s, { u"x"_s }, { } };
        first.sample.status = Playback::Playing;
        Track paused { u"b"_s, PlayerKind::Music, u"two"_s, { }, { } };
        paused.sample.status = Playback::Paused;
        tracks = { first, video, paused };
        QCOMPARE(nowPlaying(tracks)->title, u"one"_s);
        Track second = first;
        second.title = u"three"_s;
        tracks.append(second);
        QCOMPARE(nowPlaying(tracks)->title, u"three"_s);
        tracks = { video, paused };
        QCOMPARE(nowPlaying(tracks), nullptr);
    }

    void formatsDurations()
    {
        QCOMPARE(formatDuration(0), u"0:00"_s);
        QCOMPARE(formatDuration(187'400'000), u"3:07"_s);
        QCOMPARE(formatDuration(3723'000'000LL), u"1:02:03"_s);
        QCOMPARE(formatDuration(-5), u"0:00"_s);
    }
};

QTEST_GUILESS_MAIN(TestNowPlaying)
#include "test_nowplaying.moc"
