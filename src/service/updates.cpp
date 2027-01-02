#include "updates.h"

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

QByteArray readSmall(const QString &file)
{
    QFile input(file);
    return input.open(QIODevice::ReadOnly) ? input.read(64 * 1024) : QByteArray();
}

} // namespace

Updates::Updates(QDBusConnection bus, QDBusConnection system, const QString &dataDir,
    const QString &installed, QObject *parent)
    : QObject(parent), m_units(UpdateUnits::make(bus, dataDir)), m_dataDir(dataDir),
      m_installed(installed)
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

bool Updates::builtHere() const
{
    return QFile::exists(
        m_dataDir + u"/releases/"_s + m_installed + u'/' + QLatin1String(kBuiltHereFile));
}

QString Updates::manager() const
{
    return m_units->manager();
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
    m_units->readState([this](State state) { setState(state); });
}

void Updates::setEnabled(bool enabled, std::function<void(bool)> done)
{
    m_units->setEnabled(enabled, [this, done = std::move(done)](bool ok) {
        refresh();
        done(ok);
    });
}

void Updates::updateNow(std::function<void(bool)> done)
{
    qCInfo(lcUpdates) << "update asked for from the settings";
    // The unit cannot tell a person from the night.
    QFile::remove(m_dataDir + u'/' + QLatin1String(kBuildFailedFile));
    m_units->startUpdate(std::move(done));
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
    m_units->readState([this, why](State state) {
        setState(state);
        if (state != State::On)
            return;
        qCInfo(lcUpdates).noquote() << "starting the update:" << why;
        m_units->startUpdate([this, why](bool ok) {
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
