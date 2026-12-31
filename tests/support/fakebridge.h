// The suite's bridge as far as Ambient asks it (contracts, section 5): Begin with and without
// options, End and List of org.bigscreen.Bridge.Interruptions. Every call is recorded in order.
#pragma once

#include "fakebusobject.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <utility>

namespace fake {

class FakeBridge : public FakeBusObject {
public:
    FakeBridge()
        : FakeBusObject(
              QStringLiteral("org.bigscreen.Bridge"), QStringLiteral("/org/bigscreen/Bridge"))
    {
    }

    // Begin is answered, or refused, only by release() while true.
    bool holdBegin = false;
    // Begin fails with this D-Bus error name when set.
    QString beginError;
    // A bridge before 0.14: Begin takes no options.
    bool noOptions = false;
    // Bridge 0.14: Begin does not know the option `resume`.
    bool noResume = false;
    // What the playing players answer a Begin that asks for the sound: true, false or null.
    QJsonArray released;
    // Begin with options answers this when set.
    QString beginReply;
    // End and List fail while true.
    bool refuseEnd = false;
    bool refuseList = false;
    // End is not answered while true.
    bool silentEnd = false;

    // Every call that arrived, in order: "Begin <owner> <reason> [<options>]", "End <id>", "List".
    QStringList calls;
    // What List answers.
    QList<QJsonObject> active;

    QStringList named(const QString &member) const { return calls.filter(member); }
    int held() const { return static_cast<int>(m_held.size()); }
    void release()
    {
        for (const QDBusMessage &answer : std::exchange(m_held, { }))
            send(answer);
    }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        const QString member = message.member();
        const QVariantList arguments = message.arguments();
        QStringList line { member };
        for (const QVariant &argument : arguments)
            line.append(argument.toString());
        calls.append(line.join(u' '));
        if (member == QLatin1String("Begin"))
            begin(message, arguments);
        else if (member == QLatin1String("End"))
            end(message, arguments.value(0).toString());
        else if (refuseList)
            fail(message, QStringLiteral("org.freedesktop.DBus.Error.Failed"));
        else
            reply(message, connection, { list() });
        return true;
    }

private:
    void fail(const QDBusMessage &message, const QString &error)
    {
        send(message.createErrorReply(error, QStringLiteral("refused")));
    }
    void answerBegin(const QDBusMessage &answer)
    {
        if (holdBegin)
            m_held.append(answer);
        else
            send(answer);
    }
    void refuseBegin(const QDBusMessage &message, const QString &error)
    {
        answerBegin(message.createErrorReply(error, QStringLiteral("refused")));
    }

    void begin(const QDBusMessage &message, const QVariantList &arguments)
    {
        const bool withOptions = arguments.size() == 3;
        const QString options = arguments.value(2).toString();
        if (!beginError.isEmpty())
            return refuseBegin(message, beginError);
        if (withOptions && noOptions)
            return refuseBegin(message, QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod"));
        if (withOptions && noResume && options.contains(QLatin1String("resume")))
            return refuseBegin(message, QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs"));
        const QString id = QStringLiteral("i%1").arg(++m_begun);
        active.append({ { QStringLiteral("id"), id },
            { QStringLiteral("owner"), arguments.value(0).toString() } });
        QString result = id;
        if (withOptions) {
            QJsonArray players;
            for (const QJsonValue &value : std::as_const(released))
                players.append(QJsonObject { { QStringLiteral("player"), QStringLiteral("p") },
                    { QStringLiteral("app"), QStringLiteral("stremio") },
                    { QStringLiteral("released"), value } });
            result = QString::fromUtf8(
                QJsonDocument(QJsonObject { { QStringLiteral("interruption_id"), id },
                                  { QStringLiteral("players"), players } })
                    .toJson(QJsonDocument::Compact));
            if (!beginReply.isEmpty())
                result = beginReply;
        }
        answerBegin(message.createReply(result));
    }

    void end(const QDBusMessage &message, const QString &id)
    {
        active.removeIf(
            [&id](const QJsonObject &entry) { return entry.value(QLatin1String("id")) == id; });
        if (refuseEnd)
            fail(message, QStringLiteral("org.freedesktop.DBus.Error.Failed"));
        else if (!silentEnd)
            send(message.createReply());
    }

    QString list() const
    {
        QJsonArray entries;
        for (const QJsonObject &entry : active)
            entries.append(entry);
        return QString::fromUtf8(QJsonDocument(entries).toJson(QJsonDocument::Compact));
    }

    QList<QDBusMessage> m_held;
    int m_begun = 0;
};

} // namespace fake
