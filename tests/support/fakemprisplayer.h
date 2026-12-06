// An MPRIS player. Like Sendspin, it never announces Position on its own: only GetAll and Seeked
// tell where it is.
#pragma once

#include "fakebusobject.h"

namespace fake {

class FakeMprisPlayer : public FakeBusObject {
public:
    QString status = QStringLiteral("Stopped");
    QString title;
    QStringList artists;
    qlonglong lengthUs = 0;
    qlonglong positionUs = 0;
    double rate = 1.0;
    // When set, sent instead of positionUs and lengthUs: some players send doubles.
    QVariant positionValue;
    QVariant lengthValue;
    int getAlls = 0;
    // When set, GetAll is answered only by sendHeldReplies.
    bool holdReplies = false;

    explicit FakeMprisPlayer(const QString &suffix)
        : FakeBusObject(QStringLiteral("org.mpris.MediaPlayer2.") + suffix,
              QStringLiteral("/org/mpris/MediaPlayer2"))
    {
    }

    void setStatus(const QString &value)
    {
        status = value;
        emitPropertiesChanged(player(), { { QStringLiteral("PlaybackStatus"), value } });
    }
    void setTrack(const QString &newTitle, const QStringList &newArtists, qlonglong length)
    {
        title = newTitle;
        artists = newArtists;
        lengthUs = length;
        emitPropertiesChanged(player(), { { QStringLiteral("Metadata"), metadata() } });
    }
    void seek(qlonglong position)
    {
        positionUs = position;
        emitSignal(player(), QStringLiteral("Seeked"), { position });
    }
    // Signals the code under test must ignore.
    void announceOtherInterface()
    {
        emitPropertiesChanged(QStringLiteral("org.mpris.MediaPlayer2"),
            { { QStringLiteral("Identity"), QStringLiteral("x") } });
    }
    void seekWithoutPosition() { emitSignal(player(), QStringLiteral("Seeked"), { }); }
    void sendHeldReplies()
    {
        for (const QDBusMessage &message : std::as_const(m_held)) {
            QDBusMessage answer = message.createReply();
            answer.setArguments({ properties() });
            send(answer);
        }
        m_held.clear();
    }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        if (message.member() != QLatin1String("GetAll"))
            return false;
        ++getAlls;
        if (holdReplies)
            m_held.append(message);
        else
            reply(message, connection, { properties() });
        return true;
    }

private:
    QVariantMap properties() const
    {
        return { { QStringLiteral("PlaybackStatus"), status },
            { QStringLiteral("Metadata"), metadata() }, { QStringLiteral("Rate"), rate },
            { QStringLiteral("Position"),
                positionValue.isValid() ? positionValue : QVariant(positionUs) } };
    }
    QList<QDBusMessage> m_held;
    static QString player() { return QStringLiteral("org.mpris.MediaPlayer2.Player"); }
    QVariantMap metadata() const
    {
        return { { QStringLiteral("xesam:title"), title },
            { QStringLiteral("xesam:artist"), artists },
            { QStringLiteral("mpris:length"),
                lengthValue.isValid() ? lengthValue : QVariant(lengthUs) } };
    }
};

} // namespace fake
