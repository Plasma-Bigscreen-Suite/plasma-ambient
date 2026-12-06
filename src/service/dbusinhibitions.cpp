#include "dbusinhibitions.h"

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusVariant>

namespace ambient {

QList<Inhibition> inhibitionsFromDBus(const QVariant &value)
{
    QList<Inhibition> result;
    if (!value.canConvert<QDBusArgument>())
        return result;
    const auto argument = value.value<QDBusArgument>();
    if (argument.currentSignature() != QLatin1String("a(ssssu)"))
        return result;
    argument.beginArray();
    while (!argument.atEnd()) {
        Inhibition entry;
        argument.beginStructure();
        argument >> entry.what >> entry.application >> entry.reason >> entry.mode >> entry.flags;
        argument.endStructure();
        result.append(entry);
    }
    argument.endArray();
    return result;
}

QList<Inhibition> readActiveInhibitions(const QDBusConnection &bus, bool *present)
{
    auto call = QDBusMessage::createMethodCall(QLatin1String(policyAgentService),
        QLatin1String(policyAgentPath), QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("Get"));
    call << QLatin1String(policyAgentInterface) << QStringLiteral("ActiveInhibitions");
    const QDBusMessage reply = bus.call(call, QDBus::Block, 2000);
    *present = reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1;
    if (!*present)
        return { };
    return inhibitionsFromDBus(reply.arguments().constFirst().value<QDBusVariant>().variant());
}

} // namespace ambient
