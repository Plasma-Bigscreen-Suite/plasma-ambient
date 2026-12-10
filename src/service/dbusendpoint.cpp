#include "dbusendpoint.h"

#include "controller.h"
#include "protocol.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>

namespace ambient {

DBusEndpoint::DBusEndpoint(Controller &controller, QDBusConnection bus, QObject *parent)
    : QObject(parent), m_bus(bus)
{
    new AmbientAdaptor(this, controller, bus);
    new LocalAdaptor(this, controller);
}

DBusEndpoint::~DBusEndpoint()
{
    if (!m_registered)
        return;
    m_bus.unregisterService(QLatin1String(kServiceName));
    m_bus.unregisterObject(QLatin1String(kObjectPath));
}

bool DBusEndpoint::publish()
{
    if (!m_bus.registerObject(QLatin1String(kObjectPath), this, QDBusConnection::ExportAdaptors))
        return false;
    const auto reply = m_bus.interface()->registerService(QLatin1String(kServiceName),
        QDBusConnectionInterface::DontQueueService, QDBusConnectionInterface::DontAllowReplacement);
    if (reply.value() != QDBusConnectionInterface::ServiceRegistered) {
        m_bus.unregisterObject(QLatin1String(kObjectPath));
        return false;
    }
    m_registered = true;
    return true;
}

AmbientAdaptor::AmbientAdaptor(
    DBusEndpoint *endpoint, Controller &controller, const QDBusConnection &bus)
    : QDBusAbstractAdaptor(endpoint), m_controller(controller), m_bus(bus)
{
    connect(&controller, &Controller::stateChanged, this, &AmbientAdaptor::StateChanged);
    connect(&controller, &Controller::statePropertyChanged, this, &AmbientAdaptor::announceState);
}

uint AmbientAdaptor::protocol() const
{
    return kProtocol;
}

QString AmbientAdaptor::version() const
{
    return m_controller.version();
}

QString AmbientAdaptor::state() const
{
    return m_controller.state();
}

QString AmbientAdaptor::Execute(const QString &request)
{
    return QString::fromUtf8(m_controller.execute(request.toUtf8()));
}

void AmbientAdaptor::announceState(const QString &state)
{
    QDBusMessage signal = QDBusMessage::createSignal(QLatin1String(kObjectPath),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
    signal << QLatin1String(kServiceName) << QVariantMap { { QStringLiteral("State"), state } }
           << QStringList { };
    m_bus.send(signal);
}

LocalAdaptor::LocalAdaptor(DBusEndpoint *endpoint, Controller &controller)
    : QDBusAbstractAdaptor(endpoint), m_endpoint(endpoint), m_controller(controller)
{
}

QString LocalAdaptor::startedBy() const
{
    switch (m_controller.session()) {
    case Session::Idle:
        return QStringLiteral("idle");
    case Session::Manual:
        return QStringLiteral("request");
    case Session::None:
        break;
    }
    return QStringLiteral("none");
}

void LocalAdaptor::OpenSettings()
{
    if (m_controller.inputs().locked) {
        m_endpoint->sendErrorReply(QStringLiteral("org.bigscreen.Ambient.Error.Locked"),
            QStringLiteral("the session is locked"));
        return;
    }
    Q_EMIT m_endpoint->openSettingsRequested();
}

} // namespace ambient
