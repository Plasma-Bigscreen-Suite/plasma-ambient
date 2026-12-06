#include "nowplaying.h"

#include <QRegularExpression>
#include <QTest>

#include <cmath>
#include <limits>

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
        // Microsecond values that are not whole seconds round down.
        QCOMPARE(formatDuration(23'999'999), u"0:23"_s);
        QCOMPARE(formatDuration(199'000'001), u"3:19"_s);
        QCOMPARE(formatDuration(1), u"0:00"_s);
        QCOMPARE(formatDuration(59'999'999), u"0:59"_s);
        QCOMPARE(formatDuration(60'000'000), u"1:00"_s);
        QCOMPARE(formatDuration(3'599'999'999LL), u"59:59"_s);
        QCOMPARE(formatDuration(3'600'000'000LL), u"1:00:00"_s);
        QCOMPARE(formatDuration(36'005'000'000LL), u"10:00:05"_s);
        // Very large values stop at 99:59:59; the largest one does not overflow.
        QCOMPARE(formatDuration(360'000'000'000LL), u"99:59:59"_s);
        QCOMPARE(formatDuration(std::numeric_limits<qint64>::max()), u"99:59:59"_s);
        QCOMPARE(formatDuration(std::numeric_limits<qint64>::min()), u"0:00"_s);
    }

    void formatsFractionalSeconds()
    {
        QCOMPARE(formatSeconds(23.0), u"0:23"_s);
        QCOMPARE(formatSeconds(23.999), u"0:23"_s);
        QCOMPARE(formatSeconds(199.5), u"3:19"_s);
        QCOMPARE(formatSeconds(0.000001), u"0:00"_s);
        QCOMPARE(formatSeconds(0.0), u"0:00"_s);
        QCOMPARE(formatSeconds(-0.5), u"0:00"_s);
        QCOMPARE(formatSeconds(std::nan("")), u"0:00"_s);
        QCOMPARE(formatSeconds(std::numeric_limits<double>::infinity()), u"99:59:59"_s);
        QCOMPARE(formatSeconds(-std::numeric_limits<double>::infinity()), u"0:00"_s);
        QCOMPARE(formatSeconds(1e300), u"99:59:59"_s);
        QCOMPARE(formatSeconds(3723.75), u"1:02:03"_s);
        // Only digits and colons, whatever the value.
        static const QRegularExpression shape(u"^\\d{1,2}(:\\d{2}){1,2}$"_s);
        for (const double value : { 0.1, 1.5, 61.25, 3599.9, 86399.99, 1e9 })
            QVERIFY2(
                shape.match(formatSeconds(value)).hasMatch(), qPrintable(formatSeconds(value)));
    }
};

QTEST_GUILESS_MAIN(TestNowPlaying)
#include "test_nowplaying.moc"
