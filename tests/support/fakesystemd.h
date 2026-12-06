// The user's systemd manager (org.freedesktop.systemd1) as the service sees it for the update
// timer, and logind's PrepareForSleep signal. Both live on the test's private bus.
#pragma once

#include "fakebusobject.h"

#include <QDBusObjectPath>
#include <QSet>
#include <QStringList>

namespace fake {

class FakeSystemd : public FakeBusObject {
public:
    // What GetUnitFileState answers for the timer; empty: no such unit (an error).
    QString timerState = QStringLiteral("enabled");
    // Every call: "Method first-argument".
    QStringList calls;
    // Methods answered with an error.
    QSet<QString> refuse;

    FakeSystemd()
        : FakeBusObject(QStringLiteral("org.freedesktop.systemd1"),
              QStringLiteral("/org/freedesktop/systemd1"))
    {
    }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        const QString method = message.member();
        const QVariant first = message.arguments().value(0);
        calls.append(method + QLatin1Char(' ')
            + (first.canConvert<QStringList>() && first.typeId() == QMetaType::QStringList
                    ? first.toStringList().join(QLatin1Char(','))
                    : first.toString()));
        if (refuse.contains(method))
            return false;
        if (method == QLatin1String("GetUnitFileState")) {
            if (timerState.isEmpty())
                return false;
            reply(message, connection, { timerState });
        } else if (method == QLatin1String("EnableUnitFiles")) {
            timerState = QStringLiteral("enabled");
            reply(message, connection, { true });
        } else if (method == QLatin1String("DisableUnitFiles")) {
            timerState = QStringLiteral("disabled");
            reply(message, connection, { });
        } else if (method == QLatin1String("StartUnit") || method == QLatin1String("StopUnit")) {
            reply(message, connection,
                { QVariant::fromValue(
                    QDBusObjectPath(QStringLiteral("/org/freedesktop/systemd1/job/1"))) });
        } else {
            reply(message, connection, { });
        }
        return true;
    }

    QStringList started() const { return calls.filter(QStringLiteral("StartUnit ")); }
};

class FakeLogind : public FakeBusObject {
public:
    FakeLogind()
        : FakeBusObject(
              QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"))
    {
    }
    bool handleMessage(const QDBusMessage &, const QDBusConnection &) override { return false; }
    void prepareForSleep(bool sleeping)
    {
        emitSignal(QStringLiteral("org.freedesktop.login1.Manager"),
            QStringLiteral("PrepareForSleep"), { sleeping });
    }
};

} // namespace fake
