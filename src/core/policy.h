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
    DisplayTaken,
    Inhibited,
    VideoPlaying,
    VideoPaused,
    Glance,
    Assist,
    IdleRestarted,
};

QString blockerName(Blocker blocker);

struct PolicyInputs {
    bool enabled = true;
    bool idle = false;
    bool inhibited = false;
    bool locked = false;
    // A player outside the desktop has the whole display (Dolby Vision): nothing can be seen, and
    // the player needs the GPU.
    bool displayTaken = false;
    // A requested session is asking for the display; nothing shows yet.
    bool displayAsked = false;
    QString glanceState = QStringLiteral("idle");
    QString assistState = QStringLiteral("idle");
    QList<PlayerSnapshot> players;
    int pausedVideoTimeout = 300;
    int idleTimeout = 300;
    // How long ago the last hold (see `held`) let go, in milliseconds; -1 when none has.
    qint64 releasedForMs = -1;
    bool startRequested = false; // a `start` command is being handled
};

struct Decision {
    Session session = Session::None;
    Blocker blocker = Blocker::None;
};

// Whether something holds Ambient back that, when it lets go, gives the user the whole idle time
// again: a film with the whole display, an inhibition, a playing video, Glance interactive or
// fullscreen, Assist busy. The compositor's idle time runs on while they hold (a film is longer
// than the idle time), so the idle time is counted again from the moment the last of them lets go.
// A paused video is not a hold: the idle time counts from the pause, and paused_video_timeout keeps
// Ambient away besides.
bool held(const PolicyInputs &inputs);

// When the last hold let go, from what `held` was at each evaluation.
class HoldTracker {
public:
    // Records whether the inputs hold at `nowMs` (monotonic) and returns how long ago the last
    // hold let go, for PolicyInputs::releasedForMs.
    qint64 observe(bool holding, qint64 nowMs);

private:
    bool m_holding = false;
    qint64 m_releasedAtMs = -1;
};

// The session that should exist given the inputs and the current session.
//
// Locked always ends everything. A manual start overrides idle, the enabled switch, inhibitions,
// players and the peers, but not the lock; it lasts until input, `stop`, the lock, or a film that
// takes the whole display. A start during such a film asks for the display first. An idle session
// starts only when nothing blocks it, and not before the idle time has passed again since the last
// hold let go; it ends when the user is back, when Ambient is disabled, when a video starts playing
// or when a film takes the whole display. Glance and Assist appearing above a running session do
// not end it.
Decision decide(const PolicyInputs &inputs, Session current);

// Seconds until a wait ends (a paused video stops blocking, or the idle time since the last hold
// has passed), or -1 when no such wait is pending.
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
