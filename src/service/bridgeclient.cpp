#include "bridgeclient.h"

#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QTimer>

#include <memory>

Q_LOGGING_CATEGORY(lcInterruptions, "ambient.interruptions")

namespace ambient {

using namespace Qt::StringLiterals;

namespace {

const auto kOwner = QStringLiteral("ambient");
const auto kUnknownMethod = QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod");
const auto kInvalidArgs = QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs");
const auto kNoReply = QStringLiteral("org.freedesktop.DBus.Error.NoReply");
// Too many interruptions run: this one was not started, for certain.
const auto kBusy = QStringLiteral("org.bigscreen.Bridge.Error.Busy");

bool isError(const QDBusMessage &reply)
{
    return reply.type() != QDBusMessage::ReplyMessage;
}

// What a Begin with options answered: its id, and whether the players let go of the output.
Hold holdFromJson(const QString &text)
{
    const QJsonObject result = QJsonDocument::fromJson(text.toUtf8()).object();
    Hold hold { result.value("interruption_id"_L1).toString(), true, Hold::Free };
    for (const QJsonValue &player : result.value("players"_L1).toArray()) {
        const QJsonValue released = player.toObject().value("released"_L1);
        if (!released.isBool())
            hold.output = hold.output == Hold::Busy ? Hold::Busy : Hold::Unknown;
        else if (!released.toBool())
            hold.output = Hold::Busy;
    }
    return hold;
}

} // namespace

QString outputName(Hold::Output output)
{
    static const char *const names[] = { "free", "busy", "unknown" };
    return QString::fromLatin1(names[output]);
}

BridgeClient::BridgeClient(
    const QDBusConnection &bus, int timeoutMs, int takeTimeoutMs, QObject *parent)
    : QObject(parent), m_bus(bus), m_timeoutMs(timeoutMs), m_takeTimeoutMs(takeTimeoutMs),
      m_watcher(QString::fromLatin1(kBridgeService), bus, QDBusServiceWatcher::WatchForOwnerChange)
{
    connect(&m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this](const QString &, const QString &, const QString &owner) { setOwner(owner); });
    QDBusMessage query = QDBusMessage::createMethodCall(u"org.freedesktop.DBus"_s,
        u"/org/freedesktop/DBus"_s, u"org.freedesktop.DBus"_s, u"GetNameOwner"_s);
    query << QString::fromLatin1(kBridgeService);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(query, m_timeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this](QDBusPendingCallWatcher *pending) {
            pending->deleteLater();
            const QDBusMessage reply = pending->reply();
            // An owner change seen meanwhile is newer than this answer.
            if (isError(reply) || !m_owner.isEmpty())
                return;
            setOwner(reply.arguments().value(0).toString());
            // At start-up, a bridge that ran before may hold what an earlier Ambient began.
            m_unsettled = true;
            settle();
        });
}

void BridgeClient::setOwner(const QString &owner)
{
    const bool was = !m_owner.isEmpty();
    m_owner = owner;
    qCInfo(lcInterruptions) << "the bridge" << (owner.isEmpty() ? "left the bus" : "is on the bus");
    if (was) {
        m_unsettled = false;
        Q_EMIT ownerLost();
    }
}

void BridgeClient::call(
    int timeoutMs, const char *method, const QVariantList &arguments, Answer done)
{
    QDBusMessage message = QDBusMessage::createMethodCall(QString::fromLatin1(kBridgeService),
        QString::fromLatin1(kBridgePath), u"org.bigscreen.Bridge.Interruptions"_s,
        QString::fromLatin1(method));
    // The bridge is a systemd service, not D-Bus activated: never start anything.
    message.setAutoStartService(false);
    message.setArguments(arguments);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, timeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [done = std::move(done)](QDBusPendingCallWatcher *pending) {
            pending->deleteLater();
            done(pending->reply());
        });
}

void BridgeClient::begin(int timeoutMs, const QVariantList &arguments, Answer done)
{
    ++m_begun;
    ++m_waiting;
    const auto answer = [this, done = std::move(done)](const QDBusMessage &reply) {
        --m_waiting;
        done(reply);
        settle();
    };
    const auto deadline = std::make_shared<QTimer>();
    deadline->setSingleShot(true);
    deadline->setTimerType(Qt::PreciseTimer);
    connect(deadline.get(), &QTimer::timeout, this,
        [answer] { answer(QDBusMessage::createError(kNoReply, u"not answered in time"_s)); });
    deadline->start(timeoutMs);
    call(timeoutMs + kLateReplyMs, "Begin", arguments,
        [this, answer, deadline](const QDBusMessage &reply) {
            if (deadline->isActive()) {
                deadline->stop();
                answer(reply);
                return;
            }
            qCInfo(lcInterruptions) << "the bridge answered too late";
            m_unsettled = !m_owner.isEmpty();
            settle();
        });
}

std::optional<Hold> BridgeClient::holdOf(const QDBusMessage &reply, bool options)
{
    const QString text = reply.arguments().value(0).toString();
    const Hold hold = options ? holdFromJson(text) : Hold { text };
    if (!isError(reply) && !hold.id.isEmpty()) {
        qCInfo(lcInterruptions).noquote() << "playback paused; sound:" << outputName(hold.output);
        return hold;
    }
    const QString error = reply.errorName();
    qCInfo(lcInterruptions).noquote() << "nothing paused:" << error;
    // A call that ran out of time may still begin: that is looked up when its answer comes.
    if (!m_owner.isEmpty() && error != kNoReply && error != kUnknownMethod && error != kBusy)
        m_unsettled = true;
    return std::nullopt;
}

void BridgeClient::take(const QString &reason, std::function<void(std::optional<Hold>)> done)
{
    const auto withOptions = [this, done](const QDBusMessage &reply) { done(holdOf(reply, true)); };
    begin(m_takeTimeoutMs, { kOwner, reason, uR"({"release_audio":true,"resume":true})"_s },
        [this, reason, done, withOptions](const QDBusMessage &reply) {
            if (reply.errorName() == kUnknownMethod)
                begin(m_timeoutMs, { kOwner, reason },
                    [this, done](const QDBusMessage &plain) { done(holdOf(plain, false)); });
            else if (reply.errorName() == kInvalidArgs)
                begin(m_takeTimeoutMs, { kOwner, reason, uR"({"release_audio":true})"_s },
                    withOptions);
            else
                withOptions(reply);
        });
}

void BridgeClient::end(const QString &id, std::function<void()> done)
{
    m_ending.insert(id);
    call(kEndTimeoutMs, "End", { id },
        [this, id, done = std::move(done)](const QDBusMessage &reply) {
            m_ending.remove(id);
            if (isError(reply))
                qCWarning(lcInterruptions).noquote()
                    << "the bridge did not confirm the end:" << reply.errorName();
            else
                qCInfo(lcInterruptions) << "playback given back";
            done();
            settle();
        });
}

void BridgeClient::settle()
{
    if (!m_unsettled || m_waiting > 0)
        return;
    m_unsettled = false;
    Q_EMIT reconcileNeeded();
}

void BridgeClient::reconcile(const QSet<QString> &held)
{
    call(m_timeoutMs, "List", { }, [this, held, begun = m_begun](const QDBusMessage &reply) {
        if (isError(reply)) {
            // Tried again after the next Begin or End.
            qCInfo(lcInterruptions).noquote()
                << "what the bridge holds is not known:" << reply.errorName();
            m_unsettled = !m_owner.isEmpty();
            return;
        }
        // The list may show an interruption that began since, whose id `held` cannot have.
        if (m_begun != begun) {
            m_unsettled = true;
            settle();
            return;
        }
        const QByteArray list = reply.arguments().value(0).toString().toUtf8();
        for (const QJsonValue &value : QJsonDocument::fromJson(list).array()) {
            const QJsonObject entry = value.toObject();
            const QString id = entry.value("id"_L1).toString();
            if (entry.value("owner"_L1) == kOwner && !id.isEmpty() && !held.contains(id)
                && !m_ending.contains(id))
                end(id, [] { });
        }
    });
}

} // namespace ambient
