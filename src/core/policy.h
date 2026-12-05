// When Ambient may run: a pure function of what the observers report.
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace ambient {

enum class PlayerKind { Music, Video };
enum class Playback { Stopped, Paused, Playing };

Playback parsePlayback(const QString &status);

// Music players are recognised by their MPRIS bus name; every other player counts as video.
PlayerKind classifyPlayer(const QString &busName, const QStringList &musicPlayers);

struct PlayerSnapshot {
    QString busName;
    PlayerKind kind = PlayerKind::Video;
    Playback status = Playback::Stopped;
    qint64 pausedForSeconds = 0; // how long a paused player has been paused
};

// What started the current session.
enum class Session { None, Idle, Manual };

enum class Blocker {
    None,
    Locked,
    Disabled,
    NotIdle,
    Inhibited,
    VideoPlaying,
    VideoPaused,
    Glance,
    Assist,
};

QString blockerName(Blocker blocker);

struct PolicyInputs {
    bool enabled = true;
    bool idle = false;
    bool inhibited = false;
    bool locked = false;
    QString glanceState = QStringLiteral("idle");
    QString assistState = QStringLiteral("idle");
    QList<PlayerSnapshot> players;
    int pausedVideoTimeout = 300;
    bool startRequested = false; // a `start` command is being handled
};

struct Decision {
    Session session = Session::None;
    Blocker blocker = Blocker::None;
};

// The session that should exist given the inputs and the current session.
//
// Locked always ends everything. A manual start overrides idle, the enabled switch, inhibitions,
// players and the peers, but not the lock; it lasts until input, `stop` or the lock. An idle
// session starts only when nothing blocks it and ends when the user is back, when Ambient is
// disabled, or when a video starts playing. Glance and Assist appearing above a running session
// do not end it.
Decision decide(const PolicyInputs &inputs, Session current);

// Seconds until a paused video stops blocking, or -1 when no such wait is pending.
int secondsUntilRecheck(const PolicyInputs &inputs);

// Whether PolicyAgent's active inhibitions block the screen saver. Each entry is
// (what, application, reason, mode, flags): entries that only keep the machine awake ("sleep"),
// that are not blocking, or that come from an ignored application do not count.
struct Inhibition {
    QString what;
    QString application;
    QString reason;
    QString mode;
    uint flags = 0;
};
bool inhibitionsBlock(const QList<Inhibition> &inhibitions, const QStringList &ignored);

} // namespace ambient
