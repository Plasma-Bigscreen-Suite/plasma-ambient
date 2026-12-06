#include "policy.h"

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
        "inhibited",
        "video_playing",
        "video_paused",
        "glance",
        "assist",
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
    return secondsUntilRecheck(inputs) > 0;
}

Blocker idleBlocker(const PolicyInputs &inputs)
{
    if (!inputs.enabled)
        return Blocker::Disabled;
    if (!inputs.idle)
        return Blocker::NotIdle;
    if (inputs.inhibited)
        return Blocker::Inhibited;
    if (videoPlaying(inputs))
        return Blocker::VideoPlaying;
    if (videoRecentlyPaused(inputs))
        return Blocker::VideoPaused;
    if (inputs.glanceState == "interactive"_L1 || inputs.glanceState == "fullscreen"_L1)
        return Blocker::Glance;
    if (inputs.assistState != "idle"_L1)
        return Blocker::Assist;
    return Blocker::None;
}

} // namespace

Decision decide(const PolicyInputs &inputs, Session current)
{
    if (inputs.locked)
        return { Session::None, Blocker::Locked };
    if (inputs.startRequested || current == Session::Manual)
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
