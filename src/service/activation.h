// What decides when Ambient runs: the idle source and the watchers of the lock, the inhibitions,
// the peers and the players, fed into the controller.
#pragma once

#include "ports.h"

#include <QDBusConnection>
#include <QObject>
#include <QTimer>

#include <memory>

namespace ambient {

class Controller;
class InhibitionWatcher;
class LockWatcher;
class MprisWatcher;
class PeerWatcher;

class Activation : public QObject {
    Q_OBJECT
public:
    Activation(Controller &controller, IdleSource &idle, const Clock &clock, QDBusConnection bus,
        QObject *parent = nullptr);
    ~Activation() override;

    MprisWatcher &players() const { return *m_players; }
    // Runs while a paused video blocks: it fires when the paused video stops blocking.
    const QTimer &recheckTimer() const { return m_recheck; }

    // Reads the players' state into the policy again; the recheck timer calls it.
    void refreshPlayers();

Q_SIGNALS:
    void lockedChanged(bool locked);

private:
    void applySettings();
    void scheduleRecheck();

    Controller &m_controller;
    IdleSource &m_idle;
    std::unique_ptr<LockWatcher> m_lock;
    std::unique_ptr<InhibitionWatcher> m_inhibitions;
    std::unique_ptr<PeerWatcher> m_glance;
    std::unique_ptr<PeerWatcher> m_assist;
    std::unique_ptr<MprisWatcher> m_players;
    QTimer m_recheck;
    std::chrono::milliseconds m_watchedTimeout { 0 };
    IdleMode m_watchedMode = IdleMode::HonourInhibitors;
};

} // namespace ambient
