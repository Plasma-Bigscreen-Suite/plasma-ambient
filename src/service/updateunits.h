// The nightly update's timer and service (plasma-ambient-update.*) behind one interface, whatever
// runs them: systemd over D-Bus, as it always was, or the suite's command where install.sh recorded
// that systemd does not (suiteservice.h). Every call is asynchronous.
#pragma once

#include <QDBusConnection>
#include <QObject>

#include <functional>
#include <memory>

namespace ambient {

class UpdateUnits : public QObject {
public:
    enum class State { Unknown, On, Off, Missing };
    using Done = std::function<void(bool ok)>;

    // Which one it is for the installation in `dataDir`. `bus`: the session bus, for systemd.
    static std::unique_ptr<UpdateUnits> make(QDBusConnection bus, const QString &dataDir);

    // Who is asked, for messages.
    virtual QString manager() const = 0;
    // Whether the timer is on.
    virtual void readState(std::function<void(State)> done) = 0;
    // Enables and starts, or stops and disables, the timer.
    virtual void setEnabled(bool enabled, Done done) = 0;
    // Starts the update once.
    virtual void startUpdate(Done done) = 0;
};

} // namespace ambient
