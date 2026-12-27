// What Ambient asks of the suite's bridge (contracts, section 5): that what plays pauses and lets
// go of the television's sound output while a requested session shows. Every call is asynchronous
// with a timeout and never starts the bridge; without a bridge Ambient carries on.
#pragma once

#include "namewatcher.h"

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QSet>
#include <QString>
#include <QVariantList>

#include <functional>
#include <optional>

class QDBusMessage;

namespace ambient {

inline constexpr auto kBridgePath = "/org/bigscreen/Bridge";
// The bridge answers a Begin that asks for the sound output within 3 s, a plain Begin within 1 s.
inline constexpr int kPlainTimeoutMs = 1500;
inline constexpr int kTakeTimeoutMs = 4500;
inline constexpr int kEndTimeoutMs = 5000;
// How long an answer that did not come in time is still waited for before List is asked what the
// bridge began.
inline constexpr int kLateReplyMs = 30000;

// An interruption the bridge holds for Ambient.
struct Hold {
    QString id;
    // The bridge knew the options, so `output` is what it saw.
    bool options = false;
    // Whether the players let go of the television's sound output.
    enum Output { Free, Busy, Unknown } output = Unknown;
};

// "free", "busy" or "unknown", as get_state says it.
QString outputName(Hold::Output output);

class BridgeClient : public QObject {
    Q_OBJECT
public:
    explicit BridgeClient(const QDBusConnection &bus, int timeoutMs = kPlainTimeoutMs,
        int takeTimeoutMs = kTakeTimeoutMs, QObject *parent = nullptr);

    // Begin with owner "ambient", asking that what plays pauses and lets go of the sound output;
    // an older bridge is asked for what it knows. `done` gets nothing when the bridge is absent,
    // failed or did not answer in time; a Begin that was not answered is never repeated.
    void take(const QString &reason, std::function<void(std::optional<Hold>)> done);
    // End(id), once. `done` is called when the bridge answered, failed or did not answer in time.
    void end(const QString &id, std::function<void()> done);
    // Ends every interruption List shows with owner "ambient" that is not in `held`.
    void reconcile(const QSet<QString> &held);

Q_SIGNALS:
    // The bridge left the bus or another took its place: what it held for Ambient is forgotten.
    void ownerLost();
    // The bridge may hold an interruption whose id never arrived: reconcile() with the ids held.
    void reconcileNeeded();

private:
    using Answer = std::function<void(const QDBusMessage &reply)>;

    void setOwner(const QString &owner);
    void call(int timeoutMs, const char *method, const QVariantList &arguments, Answer done);
    // Begin. `done` gets the reply, or an error once `timeoutMs` passed; an answer that comes
    // after that is looked up with List.
    void begin(int timeoutMs, const QVariantList &arguments, Answer done);
    // The hold a reply names, or nothing; what a failed Begin may have begun all the same is
    // looked up.
    std::optional<Hold> holdOf(const QDBusMessage &reply, bool options);
    // Asks for a reconcile() as soon as no Begin is waited for.
    void settle();

    QDBusConnection m_bus;
    int m_timeoutMs;
    int m_takeTimeoutMs;
    QString m_owner; // the bridge's unique name; empty: not on the bus
    QDBusServiceWatcher m_watcher;
    // Begin calls: made so far, and those whose caller still waits.
    quint64 m_begun = 0;
    int m_waiting = 0;
    // The bridge may hold something for Ambient that nobody here knows.
    bool m_unsettled = false;
    // The ids whose End is on its way.
    QSet<QString> m_ending;
};

} // namespace ambient
