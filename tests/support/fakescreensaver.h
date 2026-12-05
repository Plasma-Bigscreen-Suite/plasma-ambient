// org.freedesktop.ScreenSaver: GetActive and ActiveChanged.
#pragma once

#include "fakebusobject.h"

namespace fake {

class FakeScreenSaver : public FakeBusObject {
public:
    bool active = false;

    FakeScreenSaver()
        : FakeBusObject(
              QStringLiteral("org.freedesktop.ScreenSaver"), QStringLiteral("/ScreenSaver"))
    {
    }

    void setActive(bool value)
    {
        active = value;
        emitSignal(m_service, QStringLiteral("ActiveChanged"), { value });
    }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        if (message.member() != QLatin1String("GetActive"))
            return false;
        reply(message, connection, { active });
        return true;
    }
};

} // namespace fake
