// The settings model. Every key has a default, so the component runs with no configuration.
// One table describes every key; `configure`, the settings file and the command line all
// validate against it, and nothing is guessed or coerced.
#pragma once

#include "protocol.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace ambient {

enum class KeyType {
    Bool,
    Int,
    Choice,
    Collection, // the id of a scenic collection
    Ids, // a list of Immich ids (UUIDs)
    Date, // an ISO date, or null for none
    Names, // a list of short strings; only read from the settings file
};

struct KeySpec {
    const char *name;
    KeyType type;
    int minimum; // Int: lowest value. Ids and Names: unused.
    int maximum; // Int: highest value. Ids and Names: most items.
    const char *choices; // Choice: values separated by '|'.
    bool fileOnly; // not accepted by `configure`
};

const QList<KeySpec> &settingKeys();
const KeySpec *findSettingKey(const QString &name);

class Settings {
public:
    Settings();

    bool enabled() const { return flag("enabled"); }
    QString source() const { return text("source"); }
    QString collection() const { return text("collection"); }
    QString style() const { return text("style"); }
    int interval() const { return number("interval"); }
    bool showClock() const { return flag("show_clock"); }
    bool showDate() const { return flag("show_date"); }
    bool showMusic() const { return flag("show_music"); }
    int idleTimeout() const { return number("idle_timeout"); }
    QStringList albums() const { return list("albums"); }
    QStringList people() const { return list("people"); }
    QString peopleMatch() const { return text("people_match"); }
    bool favorites() const { return flag("favorites"); }
    QStringList tags() const { return list("tags"); }
    QString takenAfter() const { return text("taken_after"); }
    QString takenBefore() const { return text("taken_before"); }
    QString media() const { return text("media"); }
    QString motion() const { return text("motion"); }
    int cacheLimitMb() const { return number("cache_limit_mb"); }
    int pausedVideoTimeout() const { return number("paused_video_timeout"); }
    bool exposePhotoDetails() const { return flag("expose_photo_details"); }
    int overscan() const { return number("overscan"); }
    QStringList musicPlayers() const { return list("music_players"); }
    QStringList ignoredInhibitors() const { return list("ignored_inhibitors"); }
    QString idleSource() const { return text("idle_source"); }

    // The keys `configure` accepts and returns.
    QJsonObject configurable() const;
    // Everything, as written to the settings file.
    QJsonObject toJson() const { return m_values; }

    bool operator==(const Settings &other) const { return m_values == other.m_values; }

private:
    friend struct ConfigureResult configure(
        const Settings &, const QJsonObject &, const QStringList &);
    friend Settings settingsFromJson(const QJsonObject &, const QStringList &);

    bool flag(const char *key) const;
    int number(const char *key) const;
    QString text(const char *key) const;
    QStringList list(const char *key) const;

    QJsonObject m_values;
};

struct ConfigureResult {
    bool ok = false;
    Settings settings;
    Error error = Error::InvalidRequest;
    QString message;
};

// Applies the arguments of a `configure` command. All of them are checked before any is applied.
ConfigureResult configure(
    const Settings &current, const QJsonObject &arguments, const QStringList &collections);

// Reads a settings file. A key that is missing or not valid keeps its default.
Settings settingsFromJson(const QJsonObject &stored, const QStringList &collections);

} // namespace ambient
