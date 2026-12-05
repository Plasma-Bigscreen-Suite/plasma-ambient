#include "waylandidlenotifier.h"

#include "qwayland-ext-idle-notify-v1.h"

#include <QGuiApplication>
#include <QLoggingCategory>
#include <QWaylandClientExtensionTemplate>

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

namespace {

struct wl_seat *seat()
{
    auto *wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    return wayland ? wayland->seat() : nullptr;
}

} // namespace

WaylandIdleNotifier::WaylandIdleNotifier(QObject *parent)
    : IdleSource(parent), m_global(std::make_unique<IdleNotifierGlobal>())
{
    connect(m_global.get(), &IdleNotifierGlobal::activeChanged, this, [this] {
        qCInfo(lcIdle) << "idle notifier" << (m_global->isActive() ? "bound" : "lost");
        rewatch();
        Q_EMIT availableChanged(available());
    });
    // Binds now when the compositor has announced the global, through the handler above; and
    // again whenever the global comes back.
    m_global->initialize();
}

WaylandIdleNotifier::~WaylandIdleNotifier() = default;

bool WaylandIdleNotifier::available() const
{
    return m_global->isActive() && seat();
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
        ? m_global->get_input_idle_notification(ms, seat())
        : m_global->get_idle_notification(ms, seat());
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
