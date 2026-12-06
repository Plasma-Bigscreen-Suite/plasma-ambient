#include "waylandidlenotifier.h"

#include "qwayland-ext-idle-notify-v1.h"

#include <QLoggingCategory>
#include <QWaylandClientExtensionTemplate>

#include <wayland-client-protocol.h>

Q_LOGGING_CATEGORY(lcIdle, "ambient.idle")

namespace ambient {

class IdleNotifierGlobal : public QWaylandClientExtensionTemplate<IdleNotifierGlobal>,
                           public QtWayland::ext_idle_notifier_v1 {
public:
    IdleNotifierGlobal() : QWaylandClientExtensionTemplate(2) { }
    using QWaylandClientExtension::initialize;
    ~IdleNotifierGlobal() override
    {
        if (isActive())
            destroy();
    }
};

class IdleNotification : public QObject, public QtWayland::ext_idle_notification_v1 {
    Q_OBJECT
public:
    explicit IdleNotification(struct ::ext_idle_notification_v1 *object)
        : QtWayland::ext_idle_notification_v1(object)
    {
    }
    ~IdleNotification() override { destroy(); }

Q_SIGNALS:
    void idled();
    void resumed();

protected:
    void ext_idle_notification_v1_idled() override { Q_EMIT idled(); }
    void ext_idle_notification_v1_resumed() override { Q_EMIT resumed(); }
};

// The seat the notifications are about, bound like any other global. Not taken from
// QNativeInterface::QWaylandApplication: that interface is resolved by revision (1 in Qt 6.8, 2 in
// 6.11), so a program built with an older Qt would get no seat from a newer one.
class SeatGlobal;
void releaseSeat(SeatGlobal *seat);

class SeatGlobal : public QWaylandClientExtensionTemplate<SeatGlobal, &releaseSeat> {
public:
    SeatGlobal() : QWaylandClientExtensionTemplate(1) { }
    using QWaylandClientExtension::initialize;

    static const struct ::wl_interface *interface() { return &wl_seat_interface; }
    void init(struct ::wl_registry *registry, int id, int version)
    {
        m_seat = static_cast<struct ::wl_seat *>(
            wl_registry_bind(registry, uint32_t(id), &wl_seat_interface, uint32_t(version)));
    }
    void release()
    {
        wl_seat_destroy(m_seat);
        m_seat = nullptr;
    }
    struct ::wl_seat *seat() const { return m_seat; }

private:
    struct ::wl_seat *m_seat = nullptr;
};

// When the global goes away, and at the end while bound.
void releaseSeat(SeatGlobal *seat)
{
    seat->release();
}

WaylandIdleNotifier::WaylandIdleNotifier(QObject *parent)
    : IdleSource(parent), m_global(std::make_unique<IdleNotifierGlobal>()),
      m_seat(std::make_unique<SeatGlobal>())
{
    connect(m_global.get(), &IdleNotifierGlobal::activeChanged, this, [this] {
        qCInfo(lcIdle) << "idle notifier" << (m_global->isActive() ? "bound" : "lost");
        rewatch();
        Q_EMIT availableChanged(available());
    });
    connect(m_seat.get(), &SeatGlobal::activeChanged, this, [this] {
        qCInfo(lcIdle) << "seat" << (m_seat->isActive() ? "bound" : "lost");
        rewatch();
        Q_EMIT availableChanged(available());
    });
    // Each binds now when the compositor has announced its global, through the handlers above;
    // and again whenever the global comes back.
    m_global->initialize();
    m_seat->initialize();
}

WaylandIdleNotifier::~WaylandIdleNotifier() = default;

bool WaylandIdleNotifier::available() const
{
    return m_global->isActive() && m_seat->isActive();
}

bool WaylandIdleNotifier::idle() const
{
    return m_idle;
}

int WaylandIdleNotifier::boundVersion() const
{
    return m_global->isActive() ? m_global->QtWayland::ext_idle_notifier_v1::version() : 0;
}

void WaylandIdleNotifier::watch(std::chrono::milliseconds timeout, IdleMode mode)
{
    m_timeout = timeout;
    m_mode = mode;
    m_watching = true;
    rewatch();
}

void WaylandIdleNotifier::rewatch()
{
    m_notification.reset();
    setIdle(false);
    if (!m_watching || !available())
        return;
    const auto ms = static_cast<uint32_t>(m_timeout.count());
    struct ::ext_idle_notification_v1 *object
        = m_mode == IdleMode::InputOnly && m_global->QtWayland::ext_idle_notifier_v1::version() >= 2
        ? m_global->get_input_idle_notification(ms, m_seat->seat())
        : m_global->get_idle_notification(ms, m_seat->seat());
    m_notification = std::make_unique<IdleNotification>(object);
    connect(m_notification.get(), &IdleNotification::idled, this, [this] { setIdle(true); });
    connect(m_notification.get(), &IdleNotification::resumed, this, [this] { setIdle(false); });
}

void WaylandIdleNotifier::setIdle(bool idle)
{
    if (m_idle == idle)
        return;
    m_idle = idle;
    Q_EMIT idleChanged(idle);
}

} // namespace ambient

#include "waylandidlenotifier.moc"
