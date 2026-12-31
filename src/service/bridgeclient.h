// What Ambient asks of the suite's bridge (contracts, section 5): that what plays pauses and lets
// go of the television's sound output while a requested session shows. Every call is asynchronous
// with a timeout and never starts the bridge; without a bridge Ambient carries on.
#pragma once

#include "namewatcher.h"

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QHash>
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
// How long an answer that did not come in time is still listened for.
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

    using Wanted = std::function<bool()>;
    using Done = std::function<void(std::optional<Hold>)>;

    // Begin with owner "ambient", asking that what plays pauses and lets go of the sound output;
    // an older bridge is asked for what it knows. `wanted` says whether what asked is still
    // there; call lookUpAbandoned() when that ends. `done` gets nothing when the bridge is
    // absent, failed or did not answer in time. An answer that comes after that calls `done`
    // again, with the hold: a Begin that was not answered is never repeated.
    void take(const QString &reason, Wanted wanted, Done done);
    // Says whether a session is there. List is not asked then, and what it answers is not acted
    // on: ending what it names may let a film go on under the session.
    void setActive(Wanted active) { m_active = std::move(active); }
    // Call when a session has ended. Takes that ran out of time, or failed without saying whether
    // something was started, and are not wanted any more are looked up with List; a List that
    // failed is tried again.
    void lookUpAbandoned();
    // End(id), once for each id as long as the same bridge runs, also when it failed. `done` is
    // called when the bridge answered, failed or did not answer in time.
    void end(const QString &id, std::function<void()> done);
    // Ends every interruption List shows with owner "ambient" that is not in `held`.
    void reconcile(const QSet<QString> &held);

Q_SIGNALS:
    // The bridge left the bus or another took its place: what it held for Ambient is forgotten.
    void ownerLost();
    // The bridge may hold an interruption whose id never arrived: reconcile() with the ids held.
    void reconcileNeeded();

private:
    // What Begin is asked: everything, no `resume` (bridge 0.14), no options (older).
    enum class Form { Full, ReleaseOnly, Plain };
    // A take whose hold is not known: the bridge has not answered yet, or not clearly.
    struct Take {
        QString reason;
        Wanted wanted;
        Done done;
        bool unclear = false; // ran out of time or failed: `done` was called with nothing
        bool answered = false; // no other answer comes
        bool lookedUp = false; // List was asked for it
        bool bridgeLeft = false; // the bridge that was asked is gone, and what it held with it
    };

    void setOwner(const QString &owner);
    void call(int timeoutMs, const char *method, const QVariantList &arguments,
        std::function<void(const QDBusMessage &reply)> done);
    void begin(quint64 id, Form form);
    void answered(quint64 id, Form form, const QDBusMessage &reply);
    // The caller goes on without a hold; the bridge may have started one.
    void goOnWithout(quint64 id);
    void dropAbandoned();
    // Asks for a reconcile() as soon as no session is there and no answer is waited for.
    void settle();

    QDBusConnection m_bus;
    int m_timeoutMs;
    int m_takeTimeoutMs;
    QString m_owner; // the bridge's unique name; empty: not on the bus
    QDBusServiceWatcher m_watcher;
    QHash<quint64, Take> m_takes;
    quint64 m_lastTake = 0;
    quint64 m_begun = 0; // Begin calls made so far
    Wanted m_active = [] { return false; };
    // The bridge may hold something for Ambient that nobody here knows.
    bool m_unsettled = false;
    // List failed; the end of the next session tries it again.
    bool m_listFailed = false;
    // The ids End was sent for, to the bridge that runs now.
    QSet<QString> m_ended;
};

} // namespace ambient
