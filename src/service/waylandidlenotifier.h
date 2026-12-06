// The real IdleSource: the ext_idle_notifier_v1 Wayland protocol, through Qt's public
// QWaylandClientExtensionTemplate. The only code that talks Wayland.
#pragma once

#include "ports.h"

#include <memory>

namespace ambient {

class IdleNotifierGlobal;
class IdleNotification;
class SeatGlobal;

class WaylandIdleNotifier : public IdleSource {
    Q_OBJECT
public:
    explicit WaylandIdleNotifier(QObject *parent = nullptr);
    ~WaylandIdleNotifier() override;

    bool available() const override;
    void watch(std::chrono::milliseconds timeout, IdleMode mode) override;
    bool idle() const override;

    // The protocol version the compositor gave us (0 when not bound).
    int boundVersion() const;

private:
    void rewatch();
    void setIdle(bool idle);

    std::unique_ptr<IdleNotifierGlobal> m_global;
    std::unique_ptr<SeatGlobal> m_seat;
    std::unique_ptr<IdleNotification> m_notification;
    std::chrono::milliseconds m_timeout { 0 };
    IdleMode m_mode = IdleMode::HonourInhibitors;
    bool m_watching = false;
    bool m_idle = false;
};

} // namespace ambient
