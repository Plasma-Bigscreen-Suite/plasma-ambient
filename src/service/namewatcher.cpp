#include "namewatcher.h"

#include <QDBusConnectionInterface>

namespace ambient {

NameWatcher::NameWatcher(const QString &service, QDBusConnection bus, QObject *parent)
    : QObject(parent),
      m_watcher(service, bus,
          QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration)
{
    connect(
        &m_watcher, &QDBusServiceWatcher::serviceRegistered, this, [this] { setPresent(true); });
    connect(
        &m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] { setPresent(false); });
    m_present = bus.interface()->isServiceRegistered(service).value();
}

void NameWatcher::setPresent(bool present)
{
    m_present = present;
    Q_EMIT presentChanged(present);
}

} // namespace ambient
