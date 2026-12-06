#include "updates.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QStandardPaths>

Q_LOGGING_CATEGORY(lcUpdates, "ambient.updates")

namespace ambient {

namespace {

using namespace Qt::StringLiterals;

const auto kSystemd = u"org.freedesktop.systemd1"_s;
const auto kSystemdPath = u"/org/freedesktop/systemd1"_s;
const auto kManager = u"org.freedesktop.systemd1.Manager"_s;
constexpr int kCallTimeoutMs = 5000;

QByteArray readSmall(const QString &file)
{
    QFile input(file);
    return input.open(QIODevice::ReadOnly) ? input.read(64 * 1024) : QByteArray();
}

} // namespace

Updates::Updates(QDBusConnection bus, QDBusConnection system, const QString &dataDir,
    const QString &installed, QObject *parent)
    : QObject(parent), m_bus(bus), m_dataDir(dataDir), m_installed(installed)
{
    // Without a system bus or logind there is no wake to hear of.
    if (system.isConnected()) {
        system.connect(u"org.freedesktop.login1"_s, u"/org/freedesktop/login1"_s,
            u"org.freedesktop.login1.Manager"_s, u"PrepareForSleep"_s, this,
            SLOT(prepareForSleep(bool)));
    }
    refresh();
}

QString Updates::defaultDataDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + u"/plasma-ambient"_s;
}

Updates::State Updates::state() const
{
    return m_state;
}

QString Updates::installed() const
{
    return m_installed;
}

void Updates::call(
    const QString &method, const QVariantList &arguments, std::function<void(bool)> done)
{
    QDBusMessage message = QDBusMessage::createMethodCall(kSystemd, kSystemdPath, kManager, method);
    message.setArguments(arguments);
    // Never starts systemd; it is there in every session that has the timer.
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, kCallTimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [method, done = std::move(done)](QDBusPendingCallWatcher *pending) {
            pending->deleteLater();
            const bool ok = pending->reply().type() == QDBusMessage::ReplyMessage;
            if (!ok)
                qCWarning(lcUpdates) << "systemd refused" << method << pending->reply().errorName();
            done(ok);
        });
}

void Updates::readState(std::function<void(State)> done)
{
    QDBusMessage message
        = QDBusMessage::createMethodCall(kSystemd, kSystemdPath, kManager, u"GetUnitFileState"_s);
    message << QString::fromLatin1(kUpdateTimerUnit);
    message.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, kCallTimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [done = std::move(done)](QDBusPendingCallWatcher *pending) {
            pending->deleteLater();
            const QDBusMessage reply = pending->reply();
            // No systemd, or no such unit: installed without the timer, or not installed at all.
            if (reply.type() != QDBusMessage::ReplyMessage)
                return done(State::Missing);
            done(reply.arguments().value(0).toString() == "enabled"_L1 ? State::On : State::Off);
        });
}

void Updates::setState(State state)
{
    if (state == m_state)
        return;
    m_state = state;
    Q_EMIT stateChanged();
}

void Updates::refresh()
{
    readState([this](State state) { setState(state); });
}

void Updates::setEnabled(bool enabled, std::function<void(bool)> done)
{
    const QString unit = QString::fromLatin1(kUpdateTimerUnit);
    const QStringList units { unit };
    const auto finish = [this, done = std::move(done)](bool ok) {
        refresh();
        done(ok);
    };
    // As systemctl enable --now and disable --now: the unit files, a reload, the unit.
    if (enabled) {
        call(u"EnableUnitFiles"_s, { units, false, true }, [this, unit, finish](bool ok) {
            if (!ok)
                return finish(false);
            call(u"Reload"_s, { }, [this, unit, finish](bool) {
                call(u"StartUnit"_s, { unit, u"replace"_s }, finish);
            });
        });
    } else {
        call(u"StopUnit"_s, { unit, u"replace"_s }, [this, units, finish](bool) {
            call(u"DisableUnitFiles"_s, { units, false }, [this, finish](bool ok) {
                if (!ok)
                    return finish(false);
                call(u"Reload"_s, { }, finish);
            });
        });
    }
}

void Updates::updateNow(std::function<void(bool)> done)
{
    qCInfo(lcUpdates) << "update asked for from the settings";
    call(
        u"StartUnit"_s, { QString::fromLatin1(kUpdateServiceUnit), u"replace"_s }, std::move(done));
}

UpdateRecord Updates::record() const
{
    return parseUpdateRecord(readSmall(m_dataDir + u'/' + QLatin1String(kUpdateStateFile)));
}

QString Updates::waiting() const
{
    QStringList bad;
    const QJsonArray tags
        = QJsonDocument::fromJson(readSmall(m_dataDir + u"/update.json"_s))["bad"_L1].toArray();
    for (const QJsonValue &tag : tags)
        bad.append(tag.toString());
    return waitingRelease(record(), m_installed, bad);
}

void Updates::startIfWaiting(const QString &why)
{
    if (waiting().isEmpty())
        return;
    readState([this, why](State state) {
        setState(state);
        if (state != State::On)
            return;
        qCInfo(lcUpdates).noquote() << "starting the update:" << why;
        call(u"StartUnit"_s, { QString::fromLatin1(kUpdateServiceUnit), u"replace"_s },
            [this, why](bool ok) {
                if (ok)
                    Q_EMIT started(why);
            });
    });
}

void Updates::prepareForSleep(bool sleeping)
{
    if (!sleeping)
        startIfWaiting(u"the computer woke up"_s);
}

void Updates::sessionChanged(Session session)
{
    const Session before = m_session;
    m_session = session;
    if (before != Session::Manual || session == Session::Manual || waiting().isEmpty())
        return;
    if (m_lastTry.isValid() && m_lastTry.elapsed() < m_retryGapMs)
        return;
    m_lastTry.start();
    startIfWaiting(u"nothing asked for is showing any more"_s);
}

void Updates::setRetryGapMs(qint64 gap)
{
    m_retryGapMs = gap;
}

} // namespace ambient
