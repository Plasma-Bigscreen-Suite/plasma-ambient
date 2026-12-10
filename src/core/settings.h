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
    Ids, // a list of ids of the suite-wide shape (Immich uses UUIDs)
    Date, // an ISO date, or null for none
    Names, // a list of short strings; only read from the settings file
    OptionalId, // an id of the suite-wide shape, or null for none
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

// Who changes a setting. `Remote` is a `configure` command (D-Bus, the command line, a link, the
// bridge); `Local` is the settings window on the television, which may also change the keys that
// are otherwise only read from the settings file.
enum class Origin { Remote, Local };

class Settings {
public:
    Settings();

    bool enabled() const;
    QString source() const;
    QString collection() const;
    QString style() const;
    QString minResolution() const; // any, hd, 4k or screen: see resolution.h
    QString pictureShape() const; // any or panorama: see resolution.h
    int interval() const;
    bool showClock() const;
    bool showDate() const;
    bool showMusic() const;
    int idleTimeout() const;
    QStringList albums() const;
    QStringList people() const;
    QString peopleMatch() const;
    bool favorites() const;
    QStringList tags() const;
    QString takenAfter() const;
    QString takenBefore() const;
    QString media() const;
    QString motion() const;
    int cacheLimitMb() const;
    int pausedVideoTimeout() const;
    bool exposePhotoDetails() const;
    int overscan() const;
    QString burnInProtection() const;
    QString clockPosition() const;
    QString textColor() const;
    int relocateMinutes() const;
    QStringList musicPlayers() const;
    QStringList ignoredInhibitors() const;
    QString idleSource() const;
    QString scenery() const; // photos or motion
    QString scene() const; // the motion scenery scene chosen; empty: the catalogue's first

    // The keys `configure` accepts and returns.
    QJsonObject configurable() const;
    // Everything, as written to the settings file.
    QJsonObject toJson() const;

    bool operator==(const Settings &other) const;

private:
    friend struct ConfigureResult configure(
        const Settings &, const QJsonObject &, const QStringList &, Origin);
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
ConfigureResult configure(const Settings &current, const QJsonObject &arguments,
    const QStringList &collections, Origin origin = Origin::Remote);

// Reads a settings file. A key that is missing or not valid keeps its default.
Settings settingsFromJson(const QJsonObject &stored, const QStringList &collections);

} // namespace ambient
