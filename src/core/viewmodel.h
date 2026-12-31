// The texts the view shows and the get_state document: pure functions, so the QML decides nothing.
#pragma once

#include "media.h"
#include "resolution.h"
#include "scenic.h"
#include "settings.h"

#include <QDateTime>
#include <QJsonObject>
#include <QLocale>
#include <QStringList>

#include <optional>

namespace ambient {

struct ClockText {
    QString time;
    QString date;
};

// The time in the locale's short format and the date as weekday, day and month.
ClockText clockAndDateText(const QDateTime &now, const QLocale &locale);

// "Title — Artist, Artist"; either part may be missing; empty when both are.
QString songLine(const QString &title, const QStringList &artists);

// How far through the track, 0..1; 0 when the length is unknown.
double progressFraction(qint64 positionUs, qint64 lengthUs);

// Motion scenery as get_state reports it under `footage`.
struct FootageStatus {
    bool available = false; // a session would show the footage now
    QString scene; // the scene in use; empty: none
    QStringList offline; // the scenes downloaded for offline use

    bool operator==(const FootageStatus &other) const = default;
};

struct StateInputs {
    QString version;
    bool ready = false;
    QString state; // "idle" or "active"
    QStringList capabilities;
    Settings settings;
    QList<Collection> collections;
    bool immichConfigured = false;
    bool immichConnected = false;
    std::optional<MediaItem> current;
    PictureCounts pictures;
    FootageStatus footage;
    QString sound; // "free", "busy" or "unknown" while the sound is taken; empty: it is not
};

// The full get_state result of contracts section 3. Names, URLs and keys never appear in it.
QJsonObject stateJson(const StateInputs &inputs);

// The "current" member: null without an item. An Immich photo's title and region are null unless
// the owner chose to expose photo details.
QJsonValue currentJson(const std::optional<MediaItem> &item, bool exposePhotoDetails);

} // namespace ambient
