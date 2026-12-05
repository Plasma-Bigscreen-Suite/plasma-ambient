// org.bigscreen.Ambient as the command line sees it: Execute(s) -> s and the local OpenSettings.
// Records what it was sent and answers with `answer` (the request's id filled in).
#pragma once

#include "fakebusobject.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace fake {

class FakeAmbient : public FakeBusObject {
public:
    QList<QJsonObject> requests;
    int openSettings = 0;
    QJsonObject answer { { QStringLiteral("ok"), true },
        { QStringLiteral("result"), QJsonObject() } };

    FakeAmbient()
        : FakeBusObject(
              QStringLiteral("org.bigscreen.Ambient"), QStringLiteral("/org/bigscreen/Ambient"))
    {
    }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        if (message.member() == QLatin1String("OpenSettings")
            && message.interface() == QLatin1String("org.bigscreen.Ambient.Local")) {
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
