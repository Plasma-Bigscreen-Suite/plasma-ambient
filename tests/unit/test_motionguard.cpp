#include "motionguard.h"

#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

// Frames at `fps` from `from` to `to` (ms).
void frames(PlaybackWatch &watch, double fps, qint64 from, qint64 to)
{
    for (double t = double(from); t < double(to); t += 1000.0 / fps)
        watch.frame(qint64(t));
}

} // namespace

class TestMotionGuard : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void smoothPlaybackIsProven()
    {
        PlaybackWatch watch(0, 30);
        QVERIFY(!watch.started());
        QCOMPARE(watch.check(1000), MotionFailure::None);
        frames(watch, 30, 2000, 16999);
        QVERIFY(watch.started());
        // The warm-up ends at 7 s, the first window at 17 s.
        QCOMPARE(watch.check(16999), MotionFailure::None);
        QVERIFY(!watch.proven());
        frames(watch, 30, 16999, 17100);
        QCOMPARE(watch.check(17100), MotionFailure::None);
        QVERIFY(watch.proven());
        frames(watch, 30, 17100, 40000);
        QCOMPARE(watch.check(40000), MotionFailure::None);
    }

    void aSlowStartFails()
    {
        PlaybackWatch watch(1000, 30);
        QCOMPARE(watch.check(1000 + kStartMs), MotionFailure::None);
        QCOMPARE(watch.check(1001 + kStartMs), MotionFailure::StartTimeout);
        // The verdict stays.
        frames(watch, 30, 22000, 23000);
        QCOMPARE(watch.check(23000), MotionFailure::StartTimeout);
    }

    void aGapIsAStall()
    {
        PlaybackWatch watch(0, 25);
        frames(watch, 25, 1000, 5000);
        QCOMPARE(watch.check(4960 + kStallMs), MotionFailure::None);
        QCOMPARE(watch.check(4961 + kStallMs), MotionFailure::Stalled);
    }

    void droppedFramesAreNotSmooth()
    {
        // 30 fps footage, 20 frames a second arrive: two thirds, under 80 %.
        PlaybackWatch watch(0, 30);
        frames(watch, 20, 0, 14999);
        QCOMPARE(watch.check(14999), MotionFailure::None);
        QCOMPARE(watch.check(15000), MotionFailure::NotSmooth);
        QVERIFY(!watch.proven());
        // 25 of 30 is enough.
        PlaybackWatch enough(0, 30);
        frames(enough, 25, 0, 20000);
        QCOMPARE(enough.check(20000), MotionFailure::None);
        QVERIFY(enough.proven());
        // A later window that drops fails too, judged by the frames as they come.
        PlaybackWatch later(0, 30);
        frames(later, 30, 0, 15000);
        QCOMPARE(later.check(15000), MotionFailure::None);
        QVERIFY(later.proven());
        frames(later, 10, 15000, 26000);
        QCOMPARE(later.check(26000), MotionFailure::NotSmooth);
    }

    void reportedFailuresWin()
    {
        PlaybackWatch watch(0, 30);
        watch.fail(MotionFailure::Network);
        watch.fail(MotionFailure::Error); // the first one counts
        QCOMPARE(watch.check(1), MotionFailure::Network);
        PlaybackWatch empty;
        QVERIFY(!empty.started());
    }

    void theGuardStepsDownThenBacksOff()
    {
        MotionGuard guard;
        QVERIFY(guard.mayTry(0));
        QCOMPARE(guard.maxHeight(), 0);
        // Not smooth at 2160 with a smaller copy: that one next, at once.
        QCOMPARE(guard.failed(MotionFailure::NotSmooth, 2160, true, 1000),
            MotionGuard::Next::SmallerCopy);
        QCOMPARE(guard.maxHeight(), 2159);
        QVERIFY(guard.mayTry(1000));
        QCOMPARE(guard.failures(), 0);
        // The smallest failed too: photos for 2 minutes, then 10, 30 and 60.
        QCOMPARE(guard.failed(MotionFailure::Stalled, 480, false, 1000), MotionGuard::Next::Photos);
        QCOMPARE(guard.retryAtMs(), 1000 + 2 * 60000);
        QVERIFY(!guard.mayTry(1000 + 2 * 60000 - 1));
        QVERIFY(guard.mayTry(1000 + 2 * 60000));
        QCOMPARE(guard.failed(MotionFailure::Error, 480, false, 0), MotionGuard::Next::Photos);
        QCOMPARE(guard.retryAtMs(), 10 * 60000);
        guard.failed(MotionFailure::Error, 480, false, 0);
        QCOMPARE(guard.retryAtMs(), 30 * 60000);
        guard.failed(MotionFailure::Error, 480, false, 0);
        QCOMPARE(guard.retryAtMs(), 60 * 60000);
        guard.failed(MotionFailure::Error, 480, false, 0);
        QCOMPARE(guard.retryAtMs(), 60 * 60000);
        QCOMPARE(guard.failures(), 5);
        // A smooth window starts the waits over; a change of settings tries at once.
        guard.proven();
        QCOMPARE(guard.failures(), 0);
        guard.reset();
        QVERIFY(guard.mayTry(0));
        QCOMPARE(guard.maxHeight(), 2159); // what the television decodes does not change
    }

    void theNetworkGoesToThePhotosAtOnce()
    {
        MotionGuard guard;
        QCOMPARE(guard.failed(MotionFailure::Network, 1080, true, 0), MotionGuard::Next::Photos);
        QCOMPARE(guard.maxHeight(), 0);
        QCOMPARE(guard.failed(MotionFailure::NoCopy, 0, false, 0), MotionGuard::Next::Photos);
        QCOMPARE(motionBackoffMs(1), 120000);
    }

    void failuresHaveNames()
    {
        QCOMPARE(failureName(MotionFailure::None), u"none"_s);
        QCOMPARE(failureName(MotionFailure::NoCopy), u"no playable copy"_s);
        QCOMPARE(failureName(MotionFailure::Network), u"the stream could not be fetched"_s);
        QCOMPARE(failureName(MotionFailure::StartTimeout), u"it did not start in time"_s);
        QCOMPARE(failureName(MotionFailure::Stalled), u"it stalled"_s);
        QCOMPARE(failureName(MotionFailure::NotSmooth), u"frames were dropped"_s);
        QCOMPARE(failureName(MotionFailure::Error), u"the player failed"_s);
    }
};

QTEST_GUILESS_MAIN(TestMotionGuard)
#include "test_motionguard.moc"
