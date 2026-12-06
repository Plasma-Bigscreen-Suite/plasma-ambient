#include "nowplaying.h"

#include <algorithm>
#include <cmath>

namespace ambient {

using namespace Qt::StringLiterals;

qint64 positionAt(const PlaybackSample &sample, qint64 nowMs)
{
    qint64 position = sample.positionUs;
    if (sample.status == Playback::Playing && nowMs > sample.sampledAtMs)
        position += static_cast<qint64>((nowMs - sample.sampledAtMs) * 1000 * sample.rate);
    if (sample.lengthUs > 0)
        position = qMin(position, sample.lengthUs);
    return qMax<qint64>(0, position);
}

const Track *nowPlaying(const QList<Track> &tracks)
{
    for (auto it = tracks.crbegin(); it != tracks.crend(); ++it) {
        if (it->kind == PlayerKind::Music && it->sample.status == Playback::Playing)
            return &*it;
    }
    return nullptr;
}

QString formatSeconds(double seconds)
{
    constexpr double longest = 99 * 3600 + 59 * 60 + 59;
    // Whole seconds only: no fraction can reach the text. (NaN fails both comparisons.)
    const auto total
        = static_cast<qint64>(std::floor(seconds > 0 ? std::min(seconds, longest) : 0.0));
    const qint64 hours = total / 3600;
    const QString minutes = QString::number(total / 60 % 60);
    const QString secs = QString::number(total % 60).rightJustified(2, u'0');
    if (hours > 0)
        return QString::number(hours) + u':' + minutes.rightJustified(2, u'0') + u':' + secs;
    return minutes + u':' + secs;
}

QString formatDuration(qint64 microseconds)
{
    // Whole seconds first, so no floating value is involved for ordinary lengths.
    return formatSeconds(static_cast<double>(microseconds / 1000000));
}

} // namespace ambient
