#include "displayclient.h"

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>

#include <utility>

Q_LOGGING_CATEGORY(lcDisplay, "ambient.display")

namespace ambient {

namespace {

const auto kService = QStringLiteral("org.bigscreen.ExclusiveDisplay");
const auto kPath = QStringLiteral("/org/bigscreen/ExclusiveDisplay");
const auto kProperties = QStringLiteral("org.freedesktop.DBus.Properties");
const auto kInUse = QStringLiteral("InUse");
const auto kStayPaused = QStringLiteral(R"({"resume":false})");

QDBusMessage methodCall(const QString &interface, const char *method, const QVariantList &arguments)
{
    QDBusMessage call
        = QDBusMessage::createMethodCall(kService, kPath, interface, QString::fromLatin1(method));
    // The service is D-Bus activated; Ambient is no reason to start it.
    call.setAutoStartService(false);
    call.setArguments(arguments);
    return call;
}

} // namespace

DisplayClient::DisplayClient(QDBusConnection bus, QObject *parent)
    : QObject(parent), m_bus(bus),
      m_watcher(kService, bus,
          QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration)
{
    connect(&m_watcher, &QDBusServiceWatcher::serviceRegistered, this, &DisplayClient::read);
    connect(
        &m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] { setTaken(false); });
    m_bus.connect(kService, kPath, kProperties, QStringLiteral("PropertiesChanged"), this,
        SLOT(onPropertiesChanged(QDBusMessage)));
    read();
}

void DisplayClient::read()
{
    auto *pending = new QDBusPendingCallWatcher(
        m_bus.asyncCall(methodCall(kProperties, "Get", { kService, kInUse })), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this,
        [this](QDBusPendingCallWatcher *watcher) {
            watcher->deleteLater();
            const QDBusPendingReply<QDBusVariant> reply = *watcher;
            setTaken(!reply.isError() && reply.value().variant().toBool());
        });
}

void DisplayClient::onPropertiesChanged(const QDBusMessage &message)
{
    // The object has a second interface, for images in the film.
    const QList<QVariant> arguments = message.arguments();
    if (arguments.value(0).toString() != kService)
        return;
    const QVariantMap changed = qdbus_cast<QVariantMap>(arguments.value(1));
    if (changed.contains(kInUse))
        setTaken(changed.value(kInUse).toBool());
}

void DisplayClient::setTaken(bool taken)
{
    if (taken == m_taken)
        return;
    m_taken = taken;
    qCInfo(lcDisplay) << (taken ? "a film has the display" : "the display is free");
    Q_EMIT takenChanged(taken);
}

void DisplayClient::ask(std::function<void(bool back)> done)
{
    const QDBusMessage call = methodCall(
        kService, "Yield", { QStringLiteral("ambient"), QStringLiteral("start"), kStayPaused });
    auto *pending = new QDBusPendingCallWatcher(m_bus.asyncCall(call, kYieldTimeoutMs), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this,
        [this, asked = ++m_asked, done = std::move(done)](QDBusPendingCallWatcher *watcher) {
            watcher->deleteLater();
            // An error has no JSON in it, so no id and nothing that is free.
            const QString text = watcher->reply().arguments().value(0).toString();
            const QJsonObject answer = QJsonDocument::fromJson(text.toUtf8()).object();
            const QString yield = answer.value(QLatin1String("yield_id")).toString();
            if (asked != m_asked) {
                end(yield);
                return;
            }
            m_yield = yield;
            // Free as well when the service left the bus meanwhile.
            const bool back = answer.value(QLatin1String("free")).toBool() || !m_taken;
            if (back)
                setTaken(false);
            else
                qCWarning(lcDisplay) << "the film did not give the display back";
            done(back);
        });
}

void DisplayClient::release()
{
    ++m_asked;
    end(std::exchange(m_yield, QString()));
}

void DisplayClient::end(const QString &yield)
{
    if (!yield.isEmpty())
        m_bus.send(methodCall(kService, "EndYield", { yield, kStayPaused }));
}

} // namespace ambient
