#include "viewmodel.h"

#include <QJsonArray>

#include <algorithm>

namespace ambient {

ClockText clockAndDateText(const QDateTime &now, const QLocale &locale)
{
    return { locale.toString(now.time(), QLocale::ShortFormat),
        locale.toString(now.date(), QStringLiteral("dddd d MMMM")) };
}

QString songLine(const QString &title, const QStringList &artists)
{
    const QString who = artists.join(QStringLiteral(", "));
    if (title.isEmpty())
        return who;
    if (who.isEmpty())
        return title;
    return title + QStringLiteral(" — ") + who;
}

double progressFraction(qint64 positionUs, qint64 lengthUs)
{
    if (lengthUs <= 0)
        return 0.0;
    return std::clamp(static_cast<double>(positionUs) / static_cast<double>(lengthUs), 0.0, 1.0);
}

QJsonValue currentJson(const std::optional<MediaItem> &item, bool exposePhotoDetails)
{
    if (!item)
        return QJsonValue::Null;
    const bool hidden = item->key.startsWith(QLatin1String("immich-")) && !exposePhotoDetails;
    QJsonObject current;
    current.insert(QStringLiteral("title"), hidden ? QJsonValue::Null : QJsonValue(item->title));
    current.insert(QStringLiteral("region"), hidden ? QJsonValue::Null : QJsonValue(item->region));
    current.insert(QStringLiteral("attribution"), item->attribution);
    current.insert(QStringLiteral("kind"), item->kind);
    return current;
}

QJsonObject stateJson(const StateInputs &inputs)
{
    const Settings &settings = inputs.settings;
    QJsonArray collections;
    for (const Collection &collection : inputs.collections) {
        QJsonObject entry;
        entry.insert(QStringLiteral("id"), collection.id);
        entry.insert(QStringLiteral("name"), collection.name);
        collections.append(entry);
    }
    QJsonObject immich;
    immich.insert(QStringLiteral("configured"), inputs.immichConfigured);
    immich.insert(QStringLiteral("connected"), inputs.immichConnected);
    immich.insert(QStringLiteral("albums"), QJsonArray::fromStringList(settings.albums()));
    immich.insert(QStringLiteral("people"), QJsonArray::fromStringList(settings.people()));
    immich.insert(QStringLiteral("people_match"), settings.peopleMatch());
    immich.insert(QStringLiteral("favorites"), settings.favorites());

    QJsonObject state;
    state.insert(QStringLiteral("protocol"), 1);
    state.insert(QStringLiteral("component"), QStringLiteral("ambient"));
    state.insert(QStringLiteral("version"), inputs.version);
    state.insert(QStringLiteral("ready"), inputs.ready);
    state.insert(QStringLiteral("state"), inputs.state);
    state.insert(QStringLiteral("capabilities"), QJsonArray::fromStringList(inputs.capabilities));
    // A requested session takes the television's sound (contracts, section 5).
    state.insert(QStringLiteral("features"), QJsonArray { QStringLiteral("sound_takeover") });
    state.insert(
        QStringLiteral("sound"), inputs.sound.isEmpty() ? QJsonValue() : QJsonValue(inputs.sound));
    state.insert(QStringLiteral("enabled"), settings.enabled());
    state.insert(QStringLiteral("source"), settings.source());
    state.insert(QStringLiteral("collection"), settings.collection());
    state.insert(QStringLiteral("collections"), collections);
    state.insert(QStringLiteral("style"), settings.style());
    state.insert(QStringLiteral("interval"), settings.interval());
    state.insert(QStringLiteral("show_clock"), settings.showClock());
    state.insert(QStringLiteral("show_date"), settings.showDate());
    state.insert(QStringLiteral("show_music"), settings.showMusic());
    state.insert(QStringLiteral("idle_timeout"), settings.idleTimeout());
    // Beyond the contract: the burn-in protection, so the bridge can show it.
    state.insert(QStringLiteral("burn_in_protection"), settings.burnInProtection());
    state.insert(QStringLiteral("clock_position"), settings.clockPosition());
    state.insert(QStringLiteral("text_color"), settings.textColor());
    state.insert(QStringLiteral("relocate_minutes"), settings.relocateMinutes());
    // Also beyond it: which pictures show (sharp enough, panoramas), and how many cached ones do.
    state.insert(QStringLiteral("min_resolution"), settings.minResolution());
    state.insert(QStringLiteral("picture_shape"), settings.pictureShape());
    const PictureCounts &counts = inputs.pictures;
    state.insert(QStringLiteral("pictures"),
        QJsonObject { { QStringLiteral("total"), counts.total },
            { QStringLiteral("eligible"), counts.eligible },
            { QStringLiteral("too_small"), counts.tooSmall },
            { QStringLiteral("unknown_size"), counts.unknownSize },
            { QStringLiteral("not_panorama"), counts.notPanorama },
            { QStringLiteral("showing_all"), counts.showingAll } });
    // Motion scenery: the setting, and what can play.
    state.insert(QStringLiteral("scenery"), settings.scenery());
    const FootageStatus &footage = inputs.footage;
    state.insert(QStringLiteral("footage"),
        QJsonObject { { QStringLiteral("available"), footage.available },
            { QStringLiteral("scene"),
                footage.scene.isEmpty() ? QJsonValue() : QJsonValue(footage.scene) },
            { QStringLiteral("offline"), QJsonArray::fromStringList(footage.offline) } });
    state.insert(QStringLiteral("immich"), immich);
    state.insert(
        QStringLiteral("current"), currentJson(inputs.current, settings.exposePhotoDetails()));
    return state;
}

} // namespace ambient
