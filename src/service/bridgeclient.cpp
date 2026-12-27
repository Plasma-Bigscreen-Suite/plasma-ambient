#include "bridgeclient.h"

#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QTimer>

#include <algorithm>
#include <memory>
#include <utility>

Q_LOGGING_CATEGORY(lcInterruptions, "ambient.interruptions")

namespace ambient {

using namespace Qt::StringLiterals;

namespace {

const auto kOwner = QStringLiteral("ambient");
const auto kUnknownMethod = QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod");
const auto kInvalidArgs = QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs");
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
        m_listFailed = false;
        m_ended.clear();
        m_takes.removeIf(
            [](std::pair<const quint64 &, Take &> take) { return take.second.unclear; });
        for (Take &take : m_takes)
            take.bridgeLeft = true;
        Q_EMIT ownerLost();
    }
}

void BridgeClient::call(int timeoutMs, const char *method, const QVariantList &arguments,
    std::function<void(const QDBusMessage &reply)> done)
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

void BridgeClient::take(const QString &reason, Wanted wanted, Done done)
{
    const quint64 id = ++m_lastTake;
    m_takes.insert(id, { reason, std::move(wanted), std::move(done) });
    begin(id, Form::Full);
}

void BridgeClient::begin(quint64 id, Form form)
{
    ++m_begun;
    QVariantList arguments { kOwner, m_takes.value(id).reason };
    if (form == Form::Full)
        arguments.append(uR"({"release_audio":true,"resume":true})"_s);
    else if (form == Form::ReleaseOnly)
        arguments.append(uR"({"release_audio":true})"_s);
    const int timeoutMs = form == Form::Plain ? m_timeoutMs : m_takeTimeoutMs;
    const auto deadline = std::make_shared<QTimer>();
    deadline->setSingleShot(true);
    deadline->setTimerType(Qt::PreciseTimer);
    connect(deadline.get(), &QTimer::timeout, this, [this, id] {
        qCInfo(lcInterruptions) << "the bridge did not answer in time";
        goOnWithout(id);
    });
    deadline->start(timeoutMs);
    call(timeoutMs + kLateReplyMs, "Begin", arguments,
        [this, id, form, deadline](const QDBusMessage &reply) {
            deadline->stop();
            answered(id, form, reply);
        });
}

void BridgeClient::goOnWithout(quint64 id)
{
    Take &take = m_takes[id];
    take.unclear = true;
    const Done done = take.done;
    done(std::nullopt);
    dropAbandoned();
}

void BridgeClient::answered(quint64 id, Form form, const QDBusMessage &reply)
{
    // One that is not there any more ran out of time before the bridge it asked left.
    if (!m_takes.contains(id))
        return;
    const Take take = m_takes.value(id);
    const QString text = reply.arguments().value(0).toString();
    const Hold hold = form == Form::Plain ? Hold { text } : holdFromJson(text);
    if (!isError(reply) && !hold.id.isEmpty()) {
        qCInfo(lcInterruptions).noquote() << "playback paused; sound:" << outputName(hold.output);
        m_takes.remove(id);
        take.done(hold);
        settle();
        return;
    }
    const QString error = reply.errorName();
    qCInfo(lcInterruptions).noquote() << "nothing paused:" << error;
    if (form == Form::Full && !take.unclear && take.wanted()) {
        if (error == kUnknownMethod)
            return begin(id, Form::Plain);
        if (error == kInvalidArgs)
            return begin(id, Form::ReleaseOnly);
    }
    m_takes[id].answered = true;
    if (take.unclear) {
        dropAbandoned();
        return;
    }
    // These say that nothing was started; after anything else something may have been.
    static const QStringList refusals { kUnknownMethod, kInvalidArgs, kBusy };
    if (!take.bridgeLeft && !refusals.contains(error)) {
        goOnWithout(id);
        return;
    }
    m_takes.remove(id);
    take.done(std::nullopt);
    settle();
}

void BridgeClient::lookUpAbandoned()
{
    if (std::exchange(m_listFailed, false))
        m_unsettled = true;
    dropAbandoned();
}

void BridgeClient::dropAbandoned()
{
    m_takes.removeIf([this](std::pair<const quint64 &, Take &> entry) {
        Take &take = entry.second;
        if (!take.unclear || take.wanted())
            return false;
        // Without a bridge nothing is held.
        if (!take.lookedUp && !m_owner.isEmpty())
            m_unsettled = true;
        take.lookedUp = true;
        return take.answered;
    });
    settle();
}

void BridgeClient::end(const QString &id, std::function<void()> done)
{
    if (m_ended.contains(id)) {
        done();
        return;
    }
    m_ended.insert(id);
    call(kEndTimeoutMs, "End", { id }, [this, done = std::move(done)](const QDBusMessage &reply) {
        if (isError(reply))
            qCWarning(lcInterruptions).noquote()
                << "the bridge did not confirm the end:" << reply.errorName();
        else
            qCInfo(lcInterruptions) << "playback given back";
        done();
    });
}

void BridgeClient::settle()
{
    // List may show what an answer still under way names. For a take that is wanted, that answer
    // is waited for even when it is late: it brings the hold.
    const bool waiting = std::any_of(m_takes.cbegin(), m_takes.cend(),
        [](const Take &take) { return !take.unclear || take.wanted(); });
    if (!m_unsettled || waiting || m_active())
        return;
    m_unsettled = false;
    Q_EMIT reconcileNeeded();
}

void BridgeClient::reconcile(const QSet<QString> &held)
{
    call(m_timeoutMs, "List", { }, [this, held, begun = m_begun](const QDBusMessage &reply) {
        if (isError(reply)) {
            qCInfo(lcInterruptions).noquote()
                << "what the bridge holds is not known:" << reply.errorName();
            m_listFailed = !m_owner.isEmpty();
            return;
        }
        // The list may show an interruption that began since, whose id `held` cannot have. An idle
        // session begins none, but a film must not go on under it either.
        if (m_begun != begun || m_active()) {
            m_unsettled = true;
            settle();
            return;
        }
        const QByteArray list = reply.arguments().value(0).toString().toUtf8();
        for (const QJsonValue &value : QJsonDocument::fromJson(list).array()) {
            const QJsonObject entry = value.toObject();
            const QString id = entry.value("id"_L1).toString();
            if (entry.value("owner"_L1) == kOwner && !id.isEmpty() && !held.contains(id)
                && !m_ended.contains(id))
                end(id, [] { });
        }
    });
}

} // namespace ambient
