#include "nowplaying.h"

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

QString formatDuration(qint64 microseconds)
{
    const qint64 total = qMax<qint64>(0, microseconds / 1000000);
    const qint64 hours = total / 3600;
    const qint64 minutes = (total / 60) % 60;
    const qint64 seconds = total % 60;
    if (hours > 0)
        return u"%1:%2:%3"_s.arg(hours).arg(minutes, 2, 10, u'0').arg(seconds, 2, 10, u'0');
    return u"%1:%2"_s.arg(minutes).arg(seconds, 2, 10, u'0');
}

} // namespace ambient
