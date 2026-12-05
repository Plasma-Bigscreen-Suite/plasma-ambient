#include "mpriswatcher.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>

#include <algorithm>

namespace ambient {

namespace {

const auto kPrefix = QStringLiteral("org.mpris.MediaPlayer2.");
const auto kPath = QStringLiteral("/org/mpris/MediaPlayer2");
const auto kPlayer = QStringLiteral("org.mpris.MediaPlayer2.Player");
const auto kProperties = QStringLiteral("org.freedesktop.DBus.Properties");

QStringList artistsOf(const QVariant &value)
{
    return value.canConvert<QDBusArgument>() ? qdbus_cast<QStringList>(value)
                                             : value.toStringList();
}

} // namespace

MprisWatcher::MprisWatcher(QDBusConnection bus, const Clock &clock, QObject *parent)
    : QObject(parent), m_bus(bus), m_clock(clock)
{
    m_bus.connect(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("NameOwnerChanged"), this,
        SLOT(onNameOwnerChanged(QString, QString, QString)));
    m_bus.connect(QString(), kPath, kProperties, QStringLiteral("PropertiesChanged"), this,
        SLOT(onPropertiesChanged(QDBusMessage)));
    m_bus.connect(
        QString(), kPath, kPlayer, QStringLiteral("Seeked"), this, SLOT(onSeeked(QDBusMessage)));
    const QStringList names = m_bus.interface()->registeredServiceNames().value();
    for (const QString &name : names) {
        if (name.startsWith(kPrefix))
            add(name, m_bus.interface()->serviceOwner(name).value());
    }
}

void MprisWatcher::setMusicPlayers(const QStringList &names)
{
    m_musicPlayers = names;
    for (auto it = m_players.begin(); it != m_players.end(); ++it)
        it->track.kind = classifyPlayer(it.key(), names);
    Q_EMIT changed();
}

QList<PlayerSnapshot> MprisWatcher::snapshots() const
{
    QList<PlayerSnapshot> result;
    const qint64 now = m_clock.monotonicMs();
    for (auto it = m_players.cbegin(); it != m_players.cend(); ++it) {
        const Track &track = it->track;
        const qint64 paused
            = track.sample.status == Playback::Paused ? (now - it->pausedSinceMs) / 1000 : 0;
        result.append({ it.key(), track.kind, track.sample.status, paused });
    }
    return result;
}

QList<Track> MprisWatcher::tracks() const
{
    QList<Player> players = m_players.values();
    std::sort(players.begin(), players.end(),
        [](const Player &a, const Player &b) { return a.startedMs < b.startedMs; });
    QList<Track> result;
    for (const Player &player : std::as_const(players))
        result.append(player.track);
    return result;
}

void MprisWatcher::onNameOwnerChanged(
    const QString &name, const QString &oldOwner, const QString &newOwner)
{
    if (!name.startsWith(kPrefix))
        return;
    if (!oldOwner.isEmpty()) {
        m_owners.remove(oldOwner);
        m_players.remove(name);
        Q_EMIT changed();
    }
    if (!newOwner.isEmpty())
        add(name, newOwner);
}

void MprisWatcher::add(const QString &name, const QString &owner)
{
    m_owners.insert(owner, name);
    Player player;
    player.track.busName = name;
    player.track.kind = classifyPlayer(name, m_musicPlayers);
    m_players.insert(name, player);
    readAll(name);
}

void MprisWatcher::readAll(const QString &name)
{
    QDBusMessage call
        = QDBusMessage::createMethodCall(name, kPath, kProperties, QStringLiteral("GetAll"));
    call << kPlayer;
    auto *pending = new QDBusPendingCallWatcher(m_bus.asyncCall(call), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this,
        [this, name](QDBusPendingCallWatcher *watcher) {
            watcher->deleteLater();
            const QDBusPendingReply<QVariantMap> reply = *watcher;
            if (!reply.isError())
                apply(name, reply.value());
        });
}

QString MprisWatcher::nameOf(const QString &owner) const
{
    return m_owners.value(owner);
}

void MprisWatcher::onPropertiesChanged(const QDBusMessage &message)
{
    const QString name = nameOf(message.service());
    const QList<QVariant> arguments = message.arguments();
    if (name.isEmpty() || arguments.size() < 2 || arguments.at(0).toString() != kPlayer)
        return;
    QVariantMap changed = qdbus_cast<QVariantMap>(arguments.at(1));
    // Players do not announce Position; read it again with everything else.
    readAll(name);
    apply(name, changed);
}

void MprisWatcher::onSeeked(const QDBusMessage &message)
{
    const QString name = nameOf(message.service());
    if (name.isEmpty() || message.arguments().isEmpty())
        return;
    apply(name, { { QStringLiteral("Position"), message.arguments().first() } });
}

void MprisWatcher::apply(const QString &name, const QVariantMap &properties)
{
    if (!m_players.contains(name))
        return;
    Player &player = m_players[name];
    PlaybackSample &sample = player.track.sample;
    const qint64 now = m_clock.monotonicMs();
    if (properties.contains(QStringLiteral("PlaybackStatus"))) {
        const Playback status
            = parsePlayback(properties.value(QStringLiteral("PlaybackStatus")).toString());
        if (status == Playback::Playing && sample.status != Playback::Playing)
            player.startedMs = now;
        if (status == Playback::Paused && sample.status != Playback::Paused)
            player.pausedSinceMs = now;
        if (status != sample.status) {
            // Where the track is now, before the status changes how it moves.
            sample.positionUs = positionAt(sample, now);
            sample.sampledAtMs = now;
        }
        sample.status = status;
    }
    if (properties.contains(QStringLiteral("Metadata"))) {
        const QVariantMap metadata
            = qdbus_cast<QVariantMap>(properties.value(QStringLiteral("Metadata")));
        player.track.title = metadata.value(QStringLiteral("xesam:title")).toString();
        player.track.artists = artistsOf(metadata.value(QStringLiteral("xesam:artist")));
        sample.lengthUs = metadata.value(QStringLiteral("mpris:length")).toLongLong();
    }
    if (properties.contains(QStringLiteral("Rate")))
        sample.rate = properties.value(QStringLiteral("Rate")).toDouble();
    if (properties.contains(QStringLiteral("Position"))) {
        sample.positionUs = properties.value(QStringLiteral("Position")).toLongLong();
        sample.sampledAtMs = now;
    }
    Q_EMIT changed();
}

} // namespace ambient
