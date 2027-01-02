// The nightly update (plasma-ambient-update.timer) as the service sees it, through UpdateUnits:
// the user's systemd over D-Bus (org.freedesktop.systemd1 on the session bus), where nothing is
// spawned, or the suite's command on a system without it.
//
// While a release waits to be switched to (update-state.json, written by `plasma-ambient update`),
// the update unit is started again when the computer wakes from suspend (logind's
// PrepareForSleep(false) on the system bus) and when something asked for stops showing (at most
// once in ten minutes). The timer itself runs at night and two minutes after the session starts.
// The timer off (or not installed) turns all of it off.
#pragma once

#include "policy.h"
#include "updaterecord.h"
#include "updateunits.h"

#include <QDBusConnection>
#include <QElapsedTimer>
#include <QObject>

#include <functional>
#include <memory>

namespace ambient {

inline constexpr auto kUpdateTimerUnit = "plasma-ambient-update.timer";
inline constexpr auto kUpdateServiceUnit = "plasma-ambient-update.service";

class Updates : public QObject {
    Q_OBJECT
public:
    using State = UpdateUnits::State;

    // `bus`: the session bus (systemd); `system`: the system bus (logind), may be disconnected.
    // `dataDir`: where the updater keeps its records; `installed`: the running version.
    Updates(QDBusConnection bus, QDBusConnection system, const QString &dataDir,
        const QString &installed, QObject *parent = nullptr);

    // The updater's data directory of the installed layout.
    static QString defaultDataDir();

    State state() const;
    // What is asked to change the timer, for messages: "systemd", or the suite's command.
    QString manager() const;
    // Reads the timer's state again.
    void refresh();
    // Enables and starts, or stops and disables, the timer. `done` gets whether that was done.
    void setEnabled(bool enabled, std::function<void(bool ok)> done);
    // Starts the update unit once, for a person: a release whose build failed before is built
    // again. `done` gets whether that was done.
    void updateNow(std::function<void(bool ok)> done);

    QString installed() const;
    // Whether the installed release was built on this computer.
    bool builtHere() const;
    // What the updater did last, read now.
    UpdateRecord record() const;
    // The staged release still waiting to be switched to; empty when none.
    QString waiting() const;

    // Who shows what changed: leaving a session that was asked for is a moment to switch.
    void sessionChanged(Session session);
    // The shortest time between two tries after a session (ten minutes).
    void setRetryGapMs(qint64 gap);

Q_SIGNALS:
    void stateChanged();
    // The update unit was started because a release waits; `why` says when.
    void started(const QString &why);

private Q_SLOTS:
    void prepareForSleep(bool sleeping);

private:
    void setState(State state);
    // Starts the update unit if a release waits and the timer is on (asked again, not remembered).
    void startIfWaiting(const QString &why);

    std::unique_ptr<UpdateUnits> m_units;
    QString m_dataDir;
    QString m_installed;
    State m_state = State::Unknown;
    Session m_session = Session::None;
    QElapsedTimer m_lastTry;
    qint64 m_retryGapMs = 10 * 60 * 1000;
};

} // namespace ambient
