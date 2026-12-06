// The song line: which player's track is shown and where its playback is now.
#pragma once

#include "policy.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace ambient {

// A player's position as last read, with when it was read. Some players (Sendspin) never update
// Position while playing, so the position is extrapolated from the status, the rate and the time
// of the last reading; it is read again on PropertiesChanged and Seeked.
struct PlaybackSample {
    Playback status = Playback::Stopped;
    qint64 positionUs = 0;
    qint64 lengthUs = 0; // 0 when unknown
    double rate = 1.0;
    qint64 sampledAtMs = 0; // monotonic milliseconds
};

qint64 positionAt(const PlaybackSample &sample, qint64 nowMs);

struct Track {
    QString busName;
    PlayerKind kind = PlayerKind::Video;
    QString title;
    QStringList artists;
    PlaybackSample sample;
};

// The track to show: a music player that is playing, the most recently started first (the list is
// in the order the players started playing). nullptr when none plays.
const Track *nowPlaying(const QList<Track> &tracks);

// "3:07" or "1:02:03": whole seconds, rounded down. Negative and not-a-number read 0:00; more
// than 99:59:59 reads 99:59:59.
QString formatSeconds(double seconds);
QString formatDuration(qint64 microseconds);

} // namespace ambient
