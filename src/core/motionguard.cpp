#include "motionguard.h"

namespace ambient {

using namespace Qt::StringLiterals;

QString failureName(MotionFailure failure)
{
    switch (failure) {
    case MotionFailure::None:
        return u"none"_s;
    case MotionFailure::NoCopy:
        return u"no playable copy"_s;
    case MotionFailure::Network:
        return u"the stream could not be fetched"_s;
    case MotionFailure::StartTimeout:
        return u"it did not start in time"_s;
    case MotionFailure::Stalled:
        return u"it stalled"_s;
    case MotionFailure::NotSmooth:
        return u"frames were dropped"_s;
    case MotionFailure::Error:
        break;
    }
    return u"the player failed"_s;
}

PlaybackWatch::PlaybackWatch(qint64 startMs, double fps) : m_start(startMs), m_fps(fps) { }

void PlaybackWatch::frame(qint64 nowMs)
{
    if (m_firstFrame < 0) {
        m_firstFrame = nowMs;
        m_windowStart = nowMs + kWarmupMs;
    }
    roll(nowMs);
    m_lastFrame = nowMs;
    if (nowMs >= m_windowStart)
        ++m_windowFrames;
}

// Judges every window that ended by nowMs: enough frames in it, or the decoder dropped them.
void PlaybackWatch::roll(qint64 nowMs)
{
    while (m_failure == MotionFailure::None && nowMs >= m_windowStart + kWindowMs) {
        if (m_windowFrames < kMinFrameShare * m_fps * kWindowMs / 1000.0) {
            m_failure = MotionFailure::NotSmooth;
            return;
        }
        m_proven = true;
        m_windowStart += kWindowMs;
        m_windowFrames = 0;
    }
}

void PlaybackWatch::fail(MotionFailure failure)
{
    if (m_failure == MotionFailure::None)
        m_failure = failure;
}

MotionFailure PlaybackWatch::check(qint64 nowMs)
{
    if (m_failure != MotionFailure::None)
        return m_failure;
    if (m_firstFrame < 0) {
        if (nowMs - m_start > kStartMs)
            m_failure = MotionFailure::StartTimeout;
        return m_failure;
    }
    if (nowMs - m_lastFrame > kStallMs)
        m_failure = MotionFailure::Stalled;
    else
        roll(nowMs);
    return m_failure;
}

qint64 motionBackoffMs(int failures)
{
    switch (failures) {
    case 1:
        return 2 * 60000;
    case 2:
        return 10 * 60000;
    case 3:
        return 30 * 60000;
    default:
        return 60 * 60000;
    }
}

MotionGuard::Next MotionGuard::failed(MotionFailure failure, int height, bool smaller, qint64 nowMs)
{
    const bool network = failure == MotionFailure::Network || failure == MotionFailure::NoCopy;
    if (!network && smaller) {
        m_maxHeight = height - 1;
        return Next::SmallerCopy;
    }
    ++m_failures;
    m_retryAt = nowMs + motionBackoffMs(m_failures);
    return Next::Photos;
}

void MotionGuard::proven()
{
    m_failures = 0;
}

void MotionGuard::reset()
{
    m_retryAt = 0;
}

} // namespace ambient
