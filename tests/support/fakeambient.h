// org.bigscreen.Ambient as the command line sees it: Execute(s) -> s and the local OpenSettings.
// Records what it was sent and answers with `answer` (the request's id filled in).
#pragma once

#include "fakebusobject.h"

#include <QDBusVariant>
#include <QJsonDocument>
#include <QJsonObject>

namespace fake {

class FakeAmbient : public FakeBusObject {
public:
    QList<QJsonObject> requests;
    int openSettings = 0;
    bool locked = false; // OpenSettings fails with org.bigscreen.Ambient.Error.Locked
    QString state = QStringLiteral("idle"); // the State property; empty: refuses the call
    QString startedBy; // the Local StartedBy property; empty: refuses the call (an older release)
    int stateReads = 0;
    QJsonObject answer { { QStringLiteral("ok"), true },
        { QStringLiteral("result"), QJsonObject() } };

    FakeAmbient()
        : FakeBusObject(
              QStringLiteral("org.bigscreen.Ambient"), QStringLiteral("/org/bigscreen/Ambient"))
    {
    }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        if (message.member() == QLatin1String("Get")
            && message.interface() == QLatin1String("org.freedesktop.DBus.Properties")) {
            if (message.arguments().value(0).toString()
                == QLatin1String("org.bigscreen.Ambient.Local")) {
                if (startedBy.isEmpty())
                    return false;
                reply(message, connection, { QVariant::fromValue(QDBusVariant(startedBy)) });
                return true;
            }
            if (state.isEmpty())
                return false; // an error reply
            ++stateReads;
            reply(message, connection, { QVariant::fromValue(QDBusVariant(state)) });
            return true;
        }
        if (message.member() == QLatin1String("OpenSettings")
            && message.interface() == QLatin1String("org.bigscreen.Ambient.Local")) {
            if (locked) {
                connection.send(
                    message.createErrorReply(QStringLiteral("org.bigscreen.Ambient.Error.Locked"),
                        QStringLiteral("the session is locked")));
                return true;
            }
            ++openSettings;
            reply(message, connection, { });
            return true;
        }
        if (message.member() != QLatin1String("Execute") || message.arguments().isEmpty())
            return false;
        const QJsonObject request
            = QJsonDocument::fromJson(message.arguments().constFirst().toString().toUtf8())
                  .object();
        requests.append(request);
        QJsonObject response = answer;
        response.insert(QStringLiteral("id"), request.value(QStringLiteral("id")));
        reply(message, connection,
            { QString::fromUtf8(QJsonDocument(response).toJson(QJsonDocument::Compact)) });
        return true;
    }
};

} // namespace fake
