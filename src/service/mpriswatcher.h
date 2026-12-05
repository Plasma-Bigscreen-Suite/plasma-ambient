// Media players on the session bus (org.mpris.MediaPlayer2.*): their status, track and
// position. Position is read when the player says something changed (PropertiesChanged,
// Seeked), never polled; nowplaying extrapolates in between.
#pragma once

#include "nowplaying.h"
#include "policy.h"
#include "ports.h"

#include <QDBusConnection>
#include <QHash>
#include <QObject>

class QDBusMessage;

namespace ambient {

class MprisWatcher : public QObject {
    Q_OBJECT
public:
    MprisWatcher(QDBusConnection bus, const Clock &clock, QObject *parent = nullptr);

    void setMusicPlayers(const QStringList &names);

    // For the policy: every player, with how long a paused one has been paused.
    QList<PlayerSnapshot> snapshots() const;
    // For the song line: the players in the order they started playing.
    QList<Track> tracks() const;

Q_SIGNALS:
    // Status, track or position of a player changed, or a player came or went.
    void changed();

private Q_SLOTS:
    void onNameOwnerChanged(const QString &name, const QString &oldOwner, const QString &newOwner);
    void onPropertiesChanged(const QDBusMessage &message);
    void onSeeked(const QDBusMessage &message);

private:
    struct Player {
        Track track;
        qint64 pausedSinceMs = 0;
        qint64 startedMs = 0; // when it last started playing; orders the tracks
    };

    void add(const QString &name, const QString &owner);
    void readAll(const QString &name);
    void apply(const QString &name, const QVariantMap &properties);
    QString nameOf(const QString &owner) const;

    QDBusConnection m_bus;
    const Clock &m_clock;
    QStringList m_musicPlayers;
    QHash<QString, Player> m_players; // by well-known name
    QHash<QString, QString> m_owners; // unique name -> well-known name
};

} // namespace ambient
