#include "policy.h"

#include <algorithm>

namespace ambient {

using namespace Qt::StringLiterals;

Playback parsePlayback(const QString &status)
{
    if (status == "Playing"_L1)
        return Playback::Playing;
    if (status == "Paused"_L1)
        return Playback::Paused;
    return Playback::Stopped;
}

PlayerKind classifyPlayer(const QString &busName, const QStringList &musicPlayers)
{
    const QString prefix = u"org.mpris.MediaPlayer2."_s;
    QString name = busName.startsWith(prefix) ? busName.mid(prefix.size()) : busName;
    name = name.section(u'.', 0, 0).toLower();
    for (const QString &music : musicPlayers) {
        if (name == music.toLower())
            return PlayerKind::Music;
    }
    return PlayerKind::Video;
}

QString blockerName(Blocker blocker)
{
    static const char *const names[] = {
        "none",
        "locked",
        "disabled",
        "not_idle",
        "display_taken",
        "inhibited",
        "video_playing",
        "video_paused",
        "glance",
        "assist",
        "idle_restarted",
    };
    return QString::fromLatin1(names[static_cast<int>(blocker)]);
}

namespace {

bool videoPlaying(const PolicyInputs &inputs)
{
    for (const PlayerSnapshot &player : inputs.players) {
        if (player.kind == PlayerKind::Video && player.status == Playback::Playing)
            return true;
    }
    return false;
}

bool videoRecentlyPaused(const PolicyInputs &inputs)
{
    for (const PlayerSnapshot &player : inputs.players) {
        if (player.kind == PlayerKind::Video && player.status == Playback::Paused
            && player.pausedForSeconds < inputs.pausedVideoTimeout)
            return true;
    }
    return false;
}

bool glanceInFront(const PolicyInputs &inputs)
{
    return inputs.glanceState == "interactive"_L1 || inputs.glanceState == "fullscreen"_L1;
}

// Milliseconds left until the idle time has passed again since the last hold let go; 0 when it
// has, or when nothing let go.
qint64 idleTimeLeftMs(const PolicyInputs &inputs)
{
    if (inputs.releasedForMs < 0)
        return 0;
    return std::max<qint64>(0, qint64(inputs.idleTimeout) * 1000 - inputs.releasedForMs);
}

Blocker idleBlocker(const PolicyInputs &inputs)
{
    if (!inputs.enabled)
        return Blocker::Disabled;
    if (!inputs.idle)
        return Blocker::NotIdle;
    if (inputs.displayTaken)
        return Blocker::DisplayTaken;
    if (inputs.inhibited)
        return Blocker::Inhibited;
    if (videoPlaying(inputs))
        return Blocker::VideoPlaying;
    if (videoRecentlyPaused(inputs))
        return Blocker::VideoPaused;
    if (glanceInFront(inputs))
        return Blocker::Glance;
    if (inputs.assistState != "idle"_L1)
        return Blocker::Assist;
    if (idleTimeLeftMs(inputs) > 0)
        return Blocker::IdleRestarted;
    return Blocker::None;
}

} // namespace

bool held(const PolicyInputs &inputs)
{
    return inputs.displayTaken || inputs.inhibited || videoPlaying(inputs) || glanceInFront(inputs)
        || inputs.assistState != "idle"_L1;
}

qint64 HoldTracker::observe(bool holding, qint64 nowMs)
{
    if (holding)
        m_releasedAtMs = -1;
    else if (m_holding)
        m_releasedAtMs = nowMs;
    m_holding = holding;
    return m_releasedAtMs < 0 ? -1 : nowMs - m_releasedAtMs;
}

Decision decide(const PolicyInputs &inputs, Session current)
{
    if (inputs.locked)
        return { Session::None, Blocker::Locked };
    if (inputs.startRequested)
        return { Session::Manual, Blocker::None };
    if (inputs.displayTaken && current != Session::None && !inputs.displayAsked)
        return { Session::None, Blocker::DisplayTaken };
    if (current == Session::Manual)
        return { Session::Manual, Blocker::None };
    if (current == Session::Idle) {
        if (!inputs.idle)
            return { Session::None, Blocker::NotIdle };
        if (!inputs.enabled)
            return { Session::None, Blocker::Disabled };
        if (videoPlaying(inputs))
            return { Session::None, Blocker::VideoPlaying };
        return { Session::Idle, Blocker::None };
    }
    const Blocker blocker = idleBlocker(inputs);
    return { blocker == Blocker::None ? Session::Idle : Session::None, blocker };
}

int secondsUntilRecheck(const PolicyInputs &inputs)
{
    int wait = -1;
    for (const PlayerSnapshot &player : inputs.players) {
        if (player.kind != PlayerKind::Video || player.status != Playback::Paused)
            continue;
        const qint64 left = inputs.pausedVideoTimeout - player.pausedForSeconds;
        if (left > 0 && (wait < 0 || left < wait))
            wait = static_cast<int>(left);
    }
    // Only while the user is idle and nothing holds: otherwise a new idle report or the next
    // change of the inputs decides.
    const qint64 idleLeftMs = inputs.idle && !held(inputs) ? idleTimeLeftMs(inputs) : 0;
    if (idleLeftMs > 0) {
        const int idleLeft = static_cast<int>((idleLeftMs + 999) / 1000);
        if (wait < 0 || idleLeft < wait)
            wait = idleLeft;
    }
    return wait;
}

bool inhibitionsBlock(const QList<Inhibition> &inhibitions, const QStringList &ignored)
{
    for (const Inhibition &inhibition : inhibitions) {
        if (inhibition.what == "sleep"_L1 || inhibition.mode != "block"_L1)
            continue;
        if (ignored.contains(inhibition.application))
            continue;
        return true;
    }
    return false;
}

} // namespace ambient
