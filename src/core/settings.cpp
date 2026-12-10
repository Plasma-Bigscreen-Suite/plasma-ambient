#include "settings.h"

#include "burnin.h"

#include <QDate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

#include <cmath>

namespace ambient {

namespace {

const char *const kDefaults = R"({
    "enabled": true,
    "source": "scenic",
    "collection": "all",
    "style": "kenburns",
    "min_resolution": "any",
    "picture_shape": "any",
    "interval": 45,
    "show_clock": true,
    "show_date": true,
    "show_music": true,
    "idle_timeout": 300,
    "albums": [],
    "people": [],
    "people_match": "any",
    "favorites": false,
    "tags": [],
    "taken_after": null,
    "taken_before": null,
    "media": "photos",
    "motion": "full",
    "cache_limit_mb": 1024,
    "paused_video_timeout": 300,
    "expose_photo_details": false,
    "overscan": 5,
    "burn_in_protection": "standard",
    "clock_position": "moving",
    "text_color": "shifting",
    "relocate_minutes": 5,
    "music_players": ["sendspin", "spotify", "mpd", "music", "elisa", "strawberry", "amberol",
                      "rhythmbox", "lollypop", "audacious", "cantata", "navidrome", "plexamp"],
    "ignored_inhibitors": ["org.kde.plasmashell"],
    "idle_source": "honour_inhibitors",
    "scenery": "photos",
    "scene": null
})";

struct Checked {
    bool ok = true;
    Error error = Error::InvalidRequest;
    QString message;
};

Checked refuse(const QString &message, Error error = Error::InvalidRequest)
{
    return { false, error, message };
}

Checked checkList(const KeySpec &spec, const QJsonValue &value, const QRegularExpression &shape)
{
    const QString name = QLatin1String(spec.name);
    if (!value.isArray())
        return refuse(name + QStringLiteral(" must be a list"));
    const QJsonArray items = value.toArray();
    if (items.size() > spec.maximum)
        return refuse(QStringLiteral("%1 takes at most %2 items").arg(name).arg(spec.maximum));
    QSet<QString> seen;
    for (const QJsonValue &item : items) {
        if (!item.isString() || !shape.match(item.toString()).hasMatch())
            return refuse(name + QStringLiteral(" has an item that is not valid"));
        if (seen.contains(item.toString()))
            return refuse(name + QStringLiteral(" names an item twice"));
        seen.insert(item.toString());
    }
    return { };
}

Checked check(const KeySpec &spec, const QJsonValue &value, const QStringList &collections)
{
    // The suite-wide id shape (contracts section 1). Ambient is never stricter than it: an
    // id of that shape that names nothing is not_found, or simply matches no photo.
    static const QRegularExpression id(QStringLiteral("^[A-Za-z0-9_.:-]{1,128}$"));
    static const QRegularExpression shortName(QStringLiteral("^[A-Za-z0-9 _.-]{1,64}$"));
    static const QRegularExpression isoDate(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}$"));
    const QString name = QLatin1String(spec.name);

    switch (spec.type) {
    case KeyType::Bool:
        return value.isBool() ? Checked { }
                              : refuse(name + QStringLiteral(" must be true or false"));
    case KeyType::Int: {
        const double number = value.toDouble();
        if (!value.isDouble() || number != std::floor(number))
            return refuse(name + QStringLiteral(" must be a whole number"));
        if (number < spec.minimum || number > spec.maximum)
            return refuse(QStringLiteral("%1 must be between %2 and %3")
                    .arg(name)
                    .arg(spec.minimum)
                    .arg(spec.maximum));
        return { };
    }
    case KeyType::Choice: {
        const QStringList choices = QString::fromLatin1(spec.choices).split(QLatin1Char('|'));
        if (!value.isString() || !choices.contains(value.toString()))
            return refuse(QStringLiteral("%1 must be one of: %2")
                    .arg(name, choices.join(QStringLiteral(", "))));
        return { };
    }
    case KeyType::Collection:
        if (!value.isString() || !id.match(value.toString()).hasMatch())
            return refuse(name + QStringLiteral(" must be a collection id"));
        if (!collections.contains(value.toString()))
            return refuse(QStringLiteral("there is no such collection"), Error::NotFound);
        return { };
    case KeyType::Ids:
        return checkList(spec, value, id);
    case KeyType::Names:
        return checkList(spec, value, shortName);
    case KeyType::OptionalId:
        if (value.isNull() || (value.isString() && id.match(value.toString()).hasMatch()))
            return { };
        return refuse(name + QStringLiteral(" must be an id, or null"));
    case KeyType::Date:
        break;
    }
    // A date: an ISO calendar date, or null for none.
    if (value.isNull())
        return { };
    if (!value.isString() || !isoDate.match(value.toString()).hasMatch()
        || !QDate::fromString(value.toString(), Qt::ISODate).isValid())
        return refuse(name + QStringLiteral(" must be a date such as 2024-06-30, or null"));
    return { };
}

Checked checkDates(const QJsonObject &values)
{
    const QString after = values.value(QLatin1String("taken_after")).toString();
    const QString before = values.value(QLatin1String("taken_before")).toString();
    if (!after.isEmpty() && !before.isEmpty() && after > before)
        return refuse(QStringLiteral("taken_after is later than taken_before"));
    return { };
}

} // namespace

const QList<KeySpec> &settingKeys()
{
    static const QList<KeySpec> keys = {
        { "enabled", KeyType::Bool, 0, 0, "", false },
        { "source", KeyType::Choice, 0, 0, "scenic|immich", false },
        { "collection", KeyType::Collection, 0, 0, "", false },
        { "style", KeyType::Choice, 0, 0, "kenburns|pan|crossfade|still|panorama", false },
        { "min_resolution", KeyType::Choice, 0, 0, "any|hd|4k|screen", false },
        { "picture_shape", KeyType::Choice, 0, 0, "any|panorama", false },
        { "interval", KeyType::Int, 5, 3600, "", false },
        { "show_clock", KeyType::Bool, 0, 0, "", false },
        { "show_date", KeyType::Bool, 0, 0, "", false },
        { "show_music", KeyType::Bool, 0, 0, "", false },
        { "idle_timeout", KeyType::Int, 30, 86400, "", false },
        { "albums", KeyType::Ids, 0, 50, "", false },
        { "people", KeyType::Ids, 0, 20, "", false },
        { "people_match", KeyType::Choice, 0, 0, "any|all", false },
        { "favorites", KeyType::Bool, 0, 0, "", false },
        { "tags", KeyType::Ids, 0, 20, "", false },
        { "taken_after", KeyType::Date, 0, 0, "", false },
        { "taken_before", KeyType::Date, 0, 0, "", false },
        { "media", KeyType::Choice, 0, 0, "photos|videos|both", false },
        { "motion", KeyType::Choice, 0, 0, "full|reduced|none", false },
        { "cache_limit_mb", KeyType::Int, 64, 65536, "", false },
        { "paused_video_timeout", KeyType::Int, 0, 86400, "", false },
        { "expose_photo_details", KeyType::Bool, 0, 0, "", false },
        { "overscan", KeyType::Int, 0, 10, "", false },
        { "burn_in_protection", KeyType::Choice, 0, 0, "off|standard|strong", false },
        { "clock_position", KeyType::Choice, 0, 0,
            "moving|top_left|top|top_right|right|bottom_right|bottom|bottom_left|left", false },
        { "text_color", KeyType::Choice, 0, 0, "white|shifting|dim", false },
        { "relocate_minutes", KeyType::Int, 1, 60, "", false },
        { "music_players", KeyType::Names, 0, 32, "", true },
        { "ignored_inhibitors", KeyType::Names, 0, 32, "", true },
        { "idle_source", KeyType::Choice, 0, 0, "honour_inhibitors|input_only", true },
        // Motion scenery (scenery.h). The scene is chosen in the settings window only, where it can
        // be previewed first.
        { "scenery", KeyType::Choice, 0, 0, "photos|motion", false },
        { "scene", KeyType::OptionalId, 0, 0, "", true },
    };
    return keys;
}

const KeySpec *findSettingKey(const QString &name)
{
    for (const KeySpec &spec : settingKeys()) {
        if (name == QLatin1String(spec.name))
            return &spec;
    }
    return nullptr;
}

Settings::Settings() : m_values(QJsonDocument::fromJson(kDefaults).object()) { }

QJsonObject Settings::configurable() const
{
    QJsonObject result;
    for (const KeySpec &spec : settingKeys()) {
        if (!spec.fileOnly)
            result.insert(QLatin1String(spec.name), m_values.value(QLatin1String(spec.name)));
    }
    return result;
}

bool Settings::enabled() const
{
    return flag("enabled");
}

QString Settings::source() const
{
    return text("source");
}

QString Settings::collection() const
{
    return text("collection");
}

QString Settings::style() const
{
    return text("style");
}

QString Settings::minResolution() const
{
    return text("min_resolution");
}

QString Settings::pictureShape() const
{
    return text("picture_shape");
}

int Settings::interval() const
{
    return number("interval");
}

bool Settings::showClock() const
{
    return flag("show_clock");
}

bool Settings::showDate() const
{
    return flag("show_date");
}

bool Settings::showMusic() const
{
    return flag("show_music");
}

int Settings::idleTimeout() const
{
    return number("idle_timeout");
}

QStringList Settings::albums() const
{
    return list("albums");
}

QStringList Settings::people() const
{
    return list("people");
}

QString Settings::peopleMatch() const
{
    return text("people_match");
}

bool Settings::favorites() const
{
    return flag("favorites");
}

QStringList Settings::tags() const
{
    return list("tags");
}

QString Settings::takenAfter() const
{
    return text("taken_after");
}

QString Settings::takenBefore() const
{
    return text("taken_before");
}

QString Settings::media() const
{
    return text("media");
}

QString Settings::motion() const
{
    return text("motion");
}

int Settings::cacheLimitMb() const
{
    return number("cache_limit_mb");
}

int Settings::pausedVideoTimeout() const
{
    return number("paused_video_timeout");
}

bool Settings::exposePhotoDetails() const
{
    return flag("expose_photo_details");
}

int Settings::overscan() const
{
    return number("overscan");
}

QString Settings::burnInProtection() const
{
    return text("burn_in_protection");
}

QString Settings::clockPosition() const
{
    return text("clock_position");
}

QString Settings::textColor() const
{
    return text("text_color");
}

int Settings::relocateMinutes() const
{
    return number("relocate_minutes");
}

QStringList Settings::musicPlayers() const
{
    return list("music_players");
}

QStringList Settings::ignoredInhibitors() const
{
    return list("ignored_inhibitors");
}

QString Settings::idleSource() const
{
    return text("idle_source");
}

QString Settings::scenery() const
{
    return text("scenery");
}

QString Settings::scene() const
{
    return text("scene");
}

QJsonObject Settings::toJson() const
{
    return m_values;
}

bool Settings::operator==(const Settings &other) const
{
    return m_values == other.m_values;
}

bool Settings::flag(const char *key) const
{
    return m_values.value(QLatin1String(key)).toBool();
}

int Settings::number(const char *key) const
{
    return m_values.value(QLatin1String(key)).toInt();
}

QString Settings::text(const char *key) const
{
    return m_values.value(QLatin1String(key)).toString();
}

QStringList Settings::list(const char *key) const
{
    QStringList items;
    for (const QJsonValue &item : m_values.value(QLatin1String(key)).toArray())
        items.append(item.toString());
    return items;
}

ConfigureResult configure(const Settings &current, const QJsonObject &arguments,
    const QStringList &collections, Origin origin)
{
    ConfigureResult result;
    result.settings = current;
    for (auto it = arguments.begin(); it != arguments.end(); ++it) {
        const KeySpec *spec = findSettingKey(it.key());
        if (!spec || (spec->fileOnly && origin == Origin::Remote)) {
            result.message = QStringLiteral("unknown argument: ") + it.key().left(64);
            return result;
        }
        const Checked checked = check(*spec, it.value(), collections);
        if (!checked.ok) {
            result.error = checked.error;
            result.message = checked.message;
            return result;
        }
        result.settings.m_values.insert(it.key(), it.value());
    }
    // A protection level sets the keys it stands for, unless they were given too.
    const QJsonValue level = arguments.value(QLatin1String("burn_in_protection"));
    if (level.isString()) {
        const QJsonObject preset = protectionPreset(parseProtection(level.toString()));
        for (auto it = preset.begin(); it != preset.end(); ++it) {
            if (!arguments.contains(it.key()))
                result.settings.m_values.insert(it.key(), it.value());
        }
    }
    const Checked dates = checkDates(result.settings.m_values);
    if (!dates.ok) {
        result.message = dates.message;
        return result;
    }
    result.ok = true;
    return result;
}

Settings settingsFromJson(const QJsonObject &stored, const QStringList &collections)
{
    Settings settings;
    for (const KeySpec &spec : settingKeys()) {
        const QString name = QLatin1String(spec.name);
        if (stored.contains(name) && check(spec, stored.value(name), collections).ok)
            settings.m_values.insert(name, stored.value(name));
    }
    if (!checkDates(settings.m_values).ok) {
        settings.m_values.insert(QLatin1String("taken_after"), QJsonValue::Null);
        settings.m_values.insert(QLatin1String("taken_before"), QJsonValue::Null);
    }
    return settings;
}

} // namespace ambient
