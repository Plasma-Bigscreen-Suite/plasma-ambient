// The session service that hands the whole display to a player outside the desktop, as far as
// Ambient asks it: InUse with PropertiesChanged, Yield and EndYield. Every call is recorded.
#pragma once

#include "fakebusobject.h"

#include <QDBusVariant>

#include <utility>

namespace fake {

class FakeDisplay : public FakeBusObject {
public:
    bool inUse = false;
    // Yield is answered only by giveBack() while true.
    bool holdYield = false;
    // What Yield says of the display in `free`.
    bool comesBack = true;
    // Yield fails while true.
    bool refuse = false;

    // "Yield <requester> <reason> <options>", "EndYield <id> <options>", in order.
    QStringList calls;
    int held() const { return static_cast<int>(m_held.size()); }

    FakeDisplay()
        : FakeBusObject(QStringLiteral("org.bigscreen.ExclusiveDisplay"),
              QStringLiteral("/org/bigscreen/ExclusiveDisplay"))
    {
    }

    void setInUse(bool value)
    {
        inUse = value;
        emitPropertiesChanged(m_service, { { QStringLiteral("InUse"), value } });
    }
    // Changes that say nothing about the display.
    void announceOthers()
    {
        emitPropertiesChanged(m_service, { }, { QStringLiteral("Yields") });
        emitPropertiesChanged(m_service + QStringLiteral(".Overlays"),
            { { QStringLiteral("Available"), true }, { QStringLiteral("InUse"), true } });
    }
    // Answers the yields that wait, with the display back first as the service does it.
    void giveBack()
    {
        for (const QDBusMessage &message : std::exchange(m_held, { }))
            answer(message);
    }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        const QString member = message.member();
        if (member == QLatin1String("Get")) {
            reply(message, connection, { QVariant::fromValue(QDBusVariant(inUse)) });
            return true;
        }
        QStringList line { member };
        for (const QVariant &argument : message.arguments())
            line.append(argument.toString());
        calls.append(line.join(u' '));
        if (member == QLatin1String("EndYield"))
            send(message.createReply());
        else if (refuse)
            send(message.createErrorReply(
                QStringLiteral("org.bigscreen.ExclusiveDisplay.Error.Limit"),
                QStringLiteral("refused")));
        else if (holdYield)
            m_held.append(message);
        else
            answer(message);
        return true;
    }

private:
    void answer(const QDBusMessage &message)
    {
        if (comesBack && inUse)
            setInUse(false);
        send(message.createReply(QStringLiteral(R"({"yield_id":"y%1","was_active":true,"free":%2})")
                .arg(++m_yields)
                .arg(QLatin1String(comesBack ? "true" : "false"))));
    }

    QList<QDBusMessage> m_held;
    int m_yields = 0;
};

} // namespace fake
