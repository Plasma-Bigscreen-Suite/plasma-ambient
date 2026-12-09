// Whether motion scenery plays smoothly, and what happens when it does not: a smaller copy first,
// then the photos for a while. Pure: the player's reports and the time come in as arguments.
//
// "Smoothly", measured on the frames the player delivers:
// - the first frame comes within kStartMs of asking to play;
// - after it, no gap between frames is longer than kStallMs (buffering, a slow network);
// - after kWarmupMs, every window of kWindowMs gets at least kMinFrameShare of the frames the
//   footage has (its frame rate times the window): fewer means the decoder drops frames;
// - the player reports no error (an unsupported codec, a broken stream) and the stream does not
//   fail (the network is down, the host refuses).
#pragma once

#include <QString>

namespace ambient {

inline constexpr qint64 kStartMs = 20000;
inline constexpr qint64 kStallMs = 10000;
inline constexpr qint64 kWarmupMs = 5000;
inline constexpr qint64 kWindowMs = 10000;
inline constexpr double kMinFrameShare = 0.8;

enum class MotionFailure {
    None,
    NoCopy, // no copy of the scene can be played here
    Network, // the stream could not be fetched
    StartTimeout,
    Stalled,
    NotSmooth,
    Error, // the player failed: codec, decoder or stream
};

QString failureName(MotionFailure failure);

// One attempt to play one copy.
class PlaybackWatch {
public:
    PlaybackWatch() = default;
    PlaybackWatch(qint64 startMs, double fps);

    void frame(qint64 nowMs);
    // The player or the stream failed.
    void fail(MotionFailure failure);
    // The failure so far, judged at nowMs; None while it plays well (or has not had time to show).
    MotionFailure check(qint64 nowMs);
    // At least one whole window played smoothly.
    bool proven() const { return m_proven; }
    bool started() const { return m_firstFrame >= 0; }

private:
    void roll(qint64 nowMs);

    qint64 m_start = 0;
    double m_fps = 0;
    qint64 m_firstFrame = -1;
    qint64 m_lastFrame = -1;
    qint64 m_windowStart = -1;
    int m_windowFrames = 0;
    bool m_proven = false;
    MotionFailure m_failure = MotionFailure::None;
};

// Across attempts, for the life of the service.
class MotionGuard {
public:
    enum class Next {
        SmallerCopy, // try the next smaller copy now
        Photos, // show the photos; try motion again at retryAtMs()
    };

    // Whether motion may be tried at nowMs.
    bool mayTry(qint64 nowMs) const { return nowMs >= m_retryAt; }
    qint64 retryAtMs() const { return m_retryAt; }
    // The tallest copy to try (0: any). Lowered when a copy fails; it stays lowered, as what this
    // television decodes does not change.
    int maxHeight() const { return m_maxHeight; }
    int failures() const { return m_failures; }

    // A copy `height` lines tall failed. `smaller` is whether the scene has a smaller playable
    // copy. A network failure (and a scene without any copy) goes to the photos at once; a copy
    // that did not play smoothly gives way to a smaller one, and the smallest to the photos. The
    // photos stay for 2 minutes after the first failure, then 10, 30 and 60 minutes.
    Next failed(MotionFailure failure, int height, bool smaller, qint64 nowMs);
    // A copy played smoothly through a window: the wait starts over at 2 minutes.
    void proven();
    // The settings changed (another scene, scenery turned on again): try again now.
    void reset();

private:
    int m_maxHeight = 0;
    int m_failures = 0;
    qint64 m_retryAt = 0;
};

// How long the photos stay after the n-th failure in a row.
qint64 motionBackoffMs(int failures);

} // namespace ambient
