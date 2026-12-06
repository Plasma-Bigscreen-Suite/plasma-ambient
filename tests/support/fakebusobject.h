// A fake service on its own connection to the session bus, so the code under test sees it as a
// separate peer that can come and go.
#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVirtualObject>

namespace fake {

class FakeBusObject : public QDBusVirtualObject {
public:
    FakeBusObject(QString service, QString path)
        : m_service(std::move(service)), m_path(std::move(path))
    {
    }
    ~FakeBusObject() override { unpublish(); }

    // Connects and takes the name. Each publish is a new connection, so a restart changes the
    // unique name like a real restart does.
    bool publish()
    {
        unpublish();
        m_connectionName = QStringLiteral("fake-%1-%2").arg(m_service).arg(++m_generation);
        m_bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, m_connectionName);
        return m_bus.isConnected() && m_bus.registerVirtualObject(m_path, this)
            && m_bus.registerService(m_service);
    }
    // Drops the connection: the name vanishes from the bus.
    void unpublish()
    {
        if (m_connectionName.isEmpty())
            return;
        m_bus.unregisterObject(m_path);
        m_bus = QDBusConnection(QString());
        QDBusConnection::disconnectFromBus(m_connectionName);
        m_connectionName.clear();
    }

    // Gives the name up but keeps the connection, so replies can still be sent.
    void releaseName() { m_bus.unregisterService(m_service); }

    QString introspect(const QString &) const override { return { }; }

protected:
    void emitSignal(const QString &interface, const QString &member, const QVariantList &arguments)
    {
        QDBusMessage message = QDBusMessage::createSignal(m_path, interface, member);
        message.setArguments(arguments);
        m_bus.send(message);
    }
    void emitPropertiesChanged(
        const QString &interface, const QVariantMap &changed, const QStringList &invalidated = { })
    {
        emitSignal(QStringLiteral("org.freedesktop.DBus.Properties"),
            QStringLiteral("PropertiesChanged"), { interface, changed, invalidated });
    }
    void send(const QDBusMessage &message) { m_bus.send(message); }
    static void reply(const QDBusMessage &message, const QDBusConnection &connection,
        const QVariantList &arguments)
    {
        QDBusMessage answer = message.createReply();
        answer.setArguments(arguments);
        connection.send(answer);
    }

    QString m_service;
    QString m_path;

private:
    QDBusConnection m_bus { QString() };
    QString m_connectionName;
    int m_generation = 0;
};

} // namespace fake
