#include "peerwatcher.h"

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>

namespace ambient {

namespace {

const auto kState = QStringLiteral("State");
const auto kIdle = QStringLiteral("idle");

} // namespace

PeerWatcher::PeerWatcher(const QString &service, QDBusConnection bus, QObject *parent)
    : QObject(parent), m_service(service), m_path(u'/' + QString(service).replace(u'.', u'/')),
      m_bus(bus),
      m_watcher(service, bus,
          QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration)
{
    connect(&m_watcher, &QDBusServiceWatcher::serviceRegistered, this, &PeerWatcher::read);
    connect(
        &m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] { setState(kIdle); });
    m_bus.connect(m_service, m_path, QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("PropertiesChanged"), this, SLOT(onPropertiesChanged(QDBusMessage)));
    read();
}

void PeerWatcher::read()
{
    QDBusMessage call = QDBusMessage::createMethodCall(m_service, m_path,
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    call << m_service << kState;
    auto *pending = new QDBusPendingCallWatcher(m_bus.asyncCall(call), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this,
        [this](QDBusPendingCallWatcher *watcher) {
            watcher->deleteLater();
            const QDBusPendingReply<QDBusVariant> reply = *watcher;
            setState(reply.isError() ? kIdle : reply.value().variant().toString());
        });
}

void PeerWatcher::onPropertiesChanged(const QDBusMessage &message)
{
    const QList<QVariant> arguments = message.arguments();
    if (arguments.size() < 3 || arguments.at(0).toString() != m_service)
        return;
    const QVariantMap changed = qdbus_cast<QVariantMap>(arguments.at(1));
    if (changed.contains(kState))
        setState(changed.value(kState).toString());
}

void PeerWatcher::setState(const QString &state)
{
    const QString value = state.isEmpty() ? kIdle : state;
    if (value == m_state)
        return;
    m_state = value;
    Q_EMIT stateChanged(value);
}

} // namespace ambient
