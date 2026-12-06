// PolicyAgent on a private bus: answers Properties.Get for ActiveInhibitions.
#pragma once

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusVirtualObject>

namespace fake {

struct FakeInhibition {
    QString what;
    QString application;
    QString reason;
    QString mode;
    uint flags = 0;
};

inline QDBusArgument &operator<<(QDBusArgument &argument, const FakeInhibition &entry)
{
    argument.beginStructure();
    argument << entry.what << entry.application << entry.reason << entry.mode << entry.flags;
    argument.endStructure();
    return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument, FakeInhibition &entry)
{
    argument.beginStructure();
    argument >> entry.what >> entry.application >> entry.reason >> entry.mode >> entry.flags;
    argument.endStructure();
    return argument;
}

} // namespace fake

Q_DECLARE_METATYPE(fake::FakeInhibition)

namespace fake {

class FakePolicyAgent : public QDBusVirtualObject {
public:
    QList<FakeInhibition> entries;
    // When set, the property is answered with this value instead of the entries.
    QVariant replacement;
    int reads = 0;

    FakePolicyAgent()
    {
        qDBusRegisterMetaType<FakeInhibition>();
        qDBusRegisterMetaType<QList<FakeInhibition>>();
    }

    bool publish(QDBusConnection bus = QDBusConnection::sessionBus())
    {
        m_bus = bus;
        return bus.registerVirtualObject(
                   QStringLiteral("/org/kde/Solid/PowerManagement/PolicyAgent"), this)
            && bus.registerService(QStringLiteral("org.kde.Solid.PowerManagement.PolicyAgent"));
    }
    void unpublish(QDBusConnection bus = QDBusConnection::sessionBus())
    {
        bus.unregisterService(QStringLiteral("org.kde.Solid.PowerManagement.PolicyAgent"));
        bus.unregisterObject(QStringLiteral("/org/kde/Solid/PowerManagement/PolicyAgent"));
    }

    // Announces new entries in PropertiesChanged, or only invalidates the property.
    void announce(const QList<FakeInhibition> &newEntries, bool invalidateOnly = false)
    {
        entries = newEntries;
        const QString interface = QStringLiteral("org.kde.Solid.PowerManagement.PolicyAgent");
        const QString property = QStringLiteral("ActiveInhibitions");
        QDBusMessage message = QDBusMessage::createSignal(
            QStringLiteral("/org/kde/Solid/PowerManagement/PolicyAgent"),
            QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
        QVariantMap changed;
        QStringList invalidated;
        if (invalidateOnly)
            invalidated << property;
        else
            changed.insert(property, QVariant::fromValue(entries));
        message << interface << changed << invalidated;
        m_bus.send(message);
    }

    QString introspect(const QString &) const override { return { }; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        if (message.member() != QLatin1String("Get"))
            return false;
        ++reads;
        const QVariant value = replacement.isValid() ? replacement : QVariant::fromValue(entries);
        connection.send(message.createReply(QVariant::fromValue(QDBusVariant(value))));
        return true;
    }

private:
    QDBusConnection m_bus { QString() };
};

} // namespace fake
