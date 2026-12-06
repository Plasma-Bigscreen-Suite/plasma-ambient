#include "lockwatcher.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcLock, "ambient.lock")

namespace ambient {

namespace {

const auto kService = QStringLiteral("org.freedesktop.ScreenSaver");
const auto kPath = QStringLiteral("/ScreenSaver");

} // namespace

LockWatcher::LockWatcher(QDBusConnection bus, QObject *parent)
    : QObject(parent), m_bus(bus),
      m_watcher(kService, bus,
          QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration)
{
    connect(&m_watcher, &QDBusServiceWatcher::serviceRegistered, this, &LockWatcher::read);
    connect(
        &m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] { setLocked(false); });
    m_bus.connect(kService, kPath, kService, QStringLiteral("ActiveChanged"), this,
        SLOT(onActiveChanged(bool)));
    read();
}

void LockWatcher::read()
{
    const QDBusMessage call
        = QDBusMessage::createMethodCall(kService, kPath, kService, QStringLiteral("GetActive"));
    auto *pending = new QDBusPendingCallWatcher(m_bus.asyncCall(call), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this,
        [this](QDBusPendingCallWatcher *watcher) {
            watcher->deleteLater();
            const QDBusPendingReply<bool> reply = *watcher;
            setLocked(!reply.isError() && reply.value());
        });
}

void LockWatcher::onActiveChanged(bool active)
{
    setLocked(active);
}

void LockWatcher::setLocked(bool locked)
{
    if (locked == m_locked)
        return;
    m_locked = locked;
    qCInfo(lcLock) << (locked ? "session locked" : "session unlocked");
    Q_EMIT lockedChanged(locked);
}

} // namespace ambient
