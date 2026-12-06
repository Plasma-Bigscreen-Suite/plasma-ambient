// A peer component (Glance, Assist): its State property and PropertiesChanged.
#pragma once

#include "fakebusobject.h"

#include <QDBusVariant>

namespace fake {

class FakeComponent : public FakeBusObject {
public:
    QString state = QStringLiteral("idle");

    explicit FakeComponent(const QString &service)
        : FakeBusObject(service, u'/' + QString(service).replace(u'.', u'/'))
    {
    }

    void setState(const QString &value)
    {
        state = value;
        emitPropertiesChanged(m_service, { { QStringLiteral("State"), value } });
    }
    // A change to another property.
    void announceOther() { emitPropertiesChanged(m_service, { { QStringLiteral("Other"), 1 } }); }
    // State of another interface on the same object.
    void announceOtherInterface(const QString &value)
    {
        emitPropertiesChanged(
            QStringLiteral("org.example.Other"), { { QStringLiteral("State"), value } });
    }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        if (message.member() != QLatin1String("Get"))
            return false;
        reply(message, connection, { QVariant::fromValue(QDBusVariant(state)) });
        return true;
    }
};

} // namespace fake
