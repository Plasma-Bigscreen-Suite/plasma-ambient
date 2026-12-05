#include "inhibitionwatcher.h"

#include "dbusinhibitions.h"

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcInhibit, "ambient.inhibit")

namespace ambient {

namespace {

const auto kProperty = QStringLiteral("ActiveInhibitions");

} // namespace

InhibitionWatcher::InhibitionWatcher(QDBusConnection bus, QObject *parent)
    : QObject(parent), m_bus(bus),
      m_watcher(QLatin1String(policyAgentService), bus,
          QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration)
{
    connect(&m_watcher, &QDBusServiceWatcher::serviceRegistered, this, &InhibitionWatcher::read);
    connect(
        &m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] { setEntries({ }); });
    m_bus.connect(QLatin1String(policyAgentService), QLatin1String(policyAgentPath),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"),
        this, SLOT(onPropertiesChanged(QDBusMessage)));
    read();
}

void InhibitionWatcher::setIgnored(const QStringList &applications)
{
    m_ignored = applications;
    setEntries(m_entries);
}

void InhibitionWatcher::read()
{
    QDBusMessage call = QDBusMessage::createMethodCall(QLatin1String(policyAgentService),
        QLatin1String(policyAgentPath), QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("Get"));
    call << QLatin1String(policyAgentInterface) << kProperty;
    auto *pending = new QDBusPendingCallWatcher(m_bus.asyncCall(call), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this,
        [this](QDBusPendingCallWatcher *watcher) {
            watcher->deleteLater();
            const QDBusPendingReply<QDBusVariant> reply = *watcher;
            setEntries(reply.isError() ? QList<Inhibition> { }
                                       : inhibitionsFromDBus(reply.value().variant()));
        });
}

void InhibitionWatcher::onPropertiesChanged(const QDBusMessage &message)
{
    const QList<QVariant> arguments = message.arguments();
    if (arguments.size() < 3)
        return;
    const QVariantMap changed = qdbus_cast<QVariantMap>(arguments.at(1));
    if (changed.contains(kProperty))
        setEntries(inhibitionsFromDBus(changed.value(kProperty)));
    else if (arguments.at(2).toStringList().contains(kProperty))
        read();
}

void InhibitionWatcher::setEntries(const QList<Inhibition> &entries)
{
    m_entries = entries;
    const bool inhibited = inhibitionsBlock(entries, m_ignored);
    if (inhibited == m_inhibited)
        return;
    m_inhibited = inhibited;
    qCInfo(lcInhibit) << (inhibited ? "inhibited" : "not inhibited");
    Q_EMIT inhibitedChanged(inhibited);
}

} // namespace ambient
