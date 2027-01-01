#include "updateunits.h"

#include "suiteservice.h"
#include "updates.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QProcess>
#include <QTimer>

Q_DECLARE_LOGGING_CATEGORY(lcUpdates)

namespace ambient {

namespace {

using namespace Qt::StringLiterals;

const auto kSystemd = u"org.freedesktop.systemd1"_s;
const auto kSystemdPath = u"/org/freedesktop/systemd1"_s;
const auto kManager = u"org.freedesktop.systemd1.Manager"_s;
constexpr int kCallTimeoutMs = 5000;
// Longer than the suite waits for a program that does not end.
constexpr int kSuiteTimeoutMs = 60000;

class SystemdUnits : public UpdateUnits {
public:
    explicit SystemdUnits(QDBusConnection bus) : m_bus(bus) { }

    QString manager() const override { return u"systemd"_s; }

    void readState(std::function<void(State)> done) override
    {
        QDBusMessage message = QDBusMessage::createMethodCall(
            kSystemd, kSystemdPath, kManager, u"GetUnitFileState"_s);
        message << QString::fromLatin1(kUpdateTimerUnit);
        message.setAutoStartService(false);
        auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, kCallTimeoutMs), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [done = std::move(done)](QDBusPendingCallWatcher *pending) {
                pending->deleteLater();
                const QDBusMessage reply = pending->reply();
                // No systemd, or no such unit: installed without the timer, or not installed at
                // all.
                if (reply.type() != QDBusMessage::ReplyMessage)
                    return done(State::Missing);
                done(
                    reply.arguments().value(0).toString() == "enabled"_L1 ? State::On : State::Off);
            });
    }

    void setEnabled(bool enabled, Done done) override
    {
        const QString unit = QString::fromLatin1(kUpdateTimerUnit);
        const QStringList units { unit };
        // As systemctl enable --now and disable --now: the unit files, a reload, the unit.
        if (enabled) {
            call(u"EnableUnitFiles"_s, { units, false, true }, [this, unit, done](bool ok) {
                if (!ok)
                    return done(false);
                call(u"Reload"_s, { }, [this, unit, done](bool) {
                    call(u"StartUnit"_s, { unit, u"replace"_s }, done);
                });
            });
        } else {
            call(u"StopUnit"_s, { unit, u"replace"_s }, [this, units, done](bool) {
                call(u"DisableUnitFiles"_s, { units, false }, [this, done](bool ok) {
                    if (!ok)
                        return done(false);
                    call(u"Reload"_s, { }, done);
                });
            });
        }
    }

    void startUpdate(Done done) override
    {
        call(u"StartUnit"_s, { QString::fromLatin1(kUpdateServiceUnit), u"replace"_s },
            std::move(done));
    }

private:
    void call(const QString &method, const QVariantList &arguments, Done done)
    {
        QDBusMessage message
            = QDBusMessage::createMethodCall(kSystemd, kSystemdPath, kManager, method);
        message.setArguments(arguments);
        // Never starts systemd; it is there in every session that has the timer.
        message.setAutoStartService(false);
        auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, kCallTimeoutMs), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [method, done = std::move(done)](QDBusPendingCallWatcher *pending) {
                pending->deleteLater();
                const bool ok = pending->reply().type() == QDBusMessage::ReplyMessage;
                if (!ok)
                    qCWarning(lcUpdates)
                        << "systemd refused" << method << pending->reply().errorName();
                done(ok);
            });
    }

    QDBusConnection m_bus;
};

class SuiteUnits : public UpdateUnits {
public:
    QString manager() const override { return u"bigscreen-suite"_s; }

    void readState(std::function<void(State)> done) override
    {
        run({ u"status"_s, QString::fromLatin1(kUpdateTimerUnit), u"--json"_s },
            [done = std::move(done)](int code, const QByteArray &printed) {
                const SuiteUnit timer = parseSuiteUnit(code, printed);
                done(!timer.installed ? State::Missing : timer.enabled ? State::On : State::Off);
            });
    }

    void setEnabled(bool enabled, Done done) override
    {
        run({ u"auto-update"_s, QString::fromLatin1(kUpdateTimerUnit),
                enabled ? u"on"_s : u"off"_s },
            agreed(std::move(done)));
    }

    void startUpdate(Done done) override
    {
        run({ u"start"_s, QString::fromLatin1(kUpdateServiceUnit) }, agreed(std::move(done)));
    }

private:
    using Ended = std::function<void(int code, const QByteArray &printed)>;

    static Ended agreed(Done done)
    {
        return [done = std::move(done)](int code, const QByteArray &printed) {
            if (code != 0)
                qCWarning(lcUpdates) << "bigscreen-suite refused" << code << printed.trimmed();
            done(code == 0);
        };
    }

    // Runs `bigscreen-suite service arguments`; `ended` gets its exit status (-1: it did not start,
    // or not end by itself) and what it printed.
    void run(const QStringList &arguments, Ended ended)
    {
        auto *process = new QProcess(this);
        process->setProcessChannelMode(QProcess::ForwardedErrorChannel);
        process->setStandardInputFile(QProcess::nullDevice());
        connect(process, &QProcess::finished, this,
            [process, ended](int code, QProcess::ExitStatus status) {
                process->deleteLater();
                ended(status == QProcess::NormalExit ? code : -1, process->readAllStandardOutput());
            });
        connect(process, &QProcess::errorOccurred, this,
            [process, ended](QProcess::ProcessError error) {
                if (error != QProcess::FailedToStart)
                    return; // it ends: finished() follows
                process->deleteLater();
                ended(-1, { });
            });
        QTimer::singleShot(kSuiteTimeoutMs, process, &QProcess::kill);
        process->start(suiteCommand(), QStringList { u"service"_s } + arguments);
    }
};

} // namespace

std::unique_ptr<UpdateUnits> UpdateUnits::make(QDBusConnection bus, const QString &dataDir)
{
    if (QFileInfo::exists(dataDir + u'/' + QLatin1String(kServicesFile)))
        return std::make_unique<SuiteUnits>();
    return std::make_unique<SystemdUnits>(bus);
}

} // namespace ambient
