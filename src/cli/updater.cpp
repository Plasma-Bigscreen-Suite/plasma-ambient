#include "updater.h"

#include "commands.h"
#include "updaterecord.h"

#include <QCoreApplication>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>

namespace ambient {

namespace {

using namespace Qt::StringLiterals;

const auto kService = u"org.bigscreen.Ambient"_s;
const auto kPath = u"/org/bigscreen/Ambient"_s;
constexpr int kCallTimeoutMs = 5000;

bool isRelease(const QString &version)
{
    static const QRegularExpression pattern(u"^\\d+\\.\\d+\\.\\d+$"_s);
    return pattern.match(version).hasMatch();
}

// The tag the releases/latest redirect points at, or empty with `error` set.
QString latestTag(const UpdaterConfig &config, QString &error)
{
    QNetworkAccessManager network;
    QNetworkRequest request(QUrl(config.releases.toString() + u"/latest"_s));
    request.setAttribute(
        QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(config.requestTimeoutMs);
    request.setHeader(
        QNetworkRequest::UserAgentHeader, u"plasma-ambient/"_s + config.runningVersion);
    QNetworkReply *reply = network.head(request);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QUrl target = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
    if (status < 300 || status > 399 || target.isEmpty()) {
        error = status == 0 ? u"no answer; is this computer online?"_s
                            : u"the release page answered %1"_s.arg(status);
        return { };
    }
    const QString tag = target.path().section(u'/', -1);
    static const QRegularExpression pattern(u"^v\\d+\\.\\d+\\.\\d+$"_s);
    if (!pattern.match(tag).hasMatch()) {
        error = u"the latest release has no version tag"_s;
        return { };
    }
    return tag;
}

QStringList badTags(const QString &file)
{
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly))
        return { };
    QStringList tags;
    for (const QJsonValue &tag : QJsonDocument::fromJson(input.readAll())[u"bad"_s].toArray())
        tags.append(tag.toString());
    return tags;
}

void rememberBad(const QString &file, const QString &tag, QTextStream &err)
{
    QJsonArray tags = QJsonArray::fromStringList(badTags(file));
    tags.append(tag);
    QSaveFile output(file);
    if (!output.open(QIODevice::WriteOnly)
        || output.write(QJsonDocument(QJsonObject { { u"bad"_s, tags } }).toJson()) < 0
        || !output.commit())
        err << "plasma-ambient: could not remember that " << tag << " failed\n";
}

// Runs `sh script arguments` to the end; its output goes to `out`. -1 when it did not finish.
int runScript(const UpdaterConfig &config, const QString &script, const QStringList &arguments,
    const QProcessEnvironment &environment, QTextStream &out)
{
    QProcess process;
    process.setProcessEnvironment(environment);
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(config.shell, QStringList { script } + arguments);
    const bool finished = process.waitForFinished(config.scriptTimeoutMs);
    if (!finished)
        process.kill();
    process.waitForFinished();
    out << QString::fromUtf8(process.readAll());
    return finished && process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
}

// Ambient's State; "idle" when the service is not running, empty when it did not answer. Never
// starts the service.
QString ambientState(QDBusConnection bus)
{
    QDBusMessage call = QDBusMessage::createMethodCall(
        kService, kPath, u"org.freedesktop.DBus.Properties"_s, u"Get"_s);
    call << kService << u"State"_s;
    call.setAutoStartService(false);
    const QDBusMessage reply = bus.call(call, QDBus::BlockWithGui, kCallTimeoutMs);
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty())
        return reply.arguments().constFirst().value<QDBusVariant>().variant().toString();
    if (reply.errorName() == u"org.freedesktop.DBus.Error.ServiceUnknown"_s
        || reply.errorName() == u"org.freedesktop.DBus.Error.NameHasNoOwner"_s)
        return u"idle"_s;
    return { };
}

// Who started what Ambient shows: "idle", "request" or "none"; empty when it did not say (an older
// release, or no service).
QString startedBy(QDBusConnection bus)
{
    QDBusMessage call = QDBusMessage::createMethodCall(
        kService, kPath, u"org.freedesktop.DBus.Properties"_s, u"Get"_s);
    call << kService + u".Local"_s << u"StartedBy"_s;
    call.setAutoStartService(false);
    const QDBusMessage reply = bus.call(call, QDBus::BlockWithGui, kCallTimeoutMs);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return { };
    return reply.arguments().constFirst().value<QDBusVariant>().variant().toString();
}

// Whether the release may be switched now: nothing is on screen, or only what Ambient started by
// itself because the television was idle (it comes back by idle after the switch). Something
// asked for (the remote, a voice command, Home Assistant, the command line) is never interrupted.
bool maySwitch(QDBusConnection bus)
{
    const QString state = ambientState(bus);
    if (state == u"idle"_s)
        return true;
    return !state.isEmpty() && startedBy(bus) == u"idle"_s;
}

void saveRecord(const QString &file, const UpdateRecord &record, QTextStream &err)
{
    QSaveFile output(file);
    if (!output.open(QIODevice::WriteOnly) || output.write(updateRecordToJson(record)) < 0
        || !output.commit())
        err << "plasma-ambient: could not write " << file << '\n';
}

QByteArray readSmall(const QString &file)
{
    QFile input(file);
    return input.open(QIODevice::ReadOnly) ? input.read(64 * 1024) : QByteArray();
}

// That `release` (its folder) was built here instead of using the released programs, and why, as
// the end of a sentence; empty when it was not.
QString builtHere(const QString &release)
{
    const QString why
        = QString::fromUtf8(readSmall(release + u'/' + QLatin1String(kBuiltHereFile))).simplified();
    return why.isEmpty()
        ? QString()
        : u"; built here, because the released programs cannot be used (%1)"_s.arg(why);
}

// The nightly update runs this, not a person: systemd names the process it started, which then is
// this one, and the suite's job says it itself (services.json). install.sh asks the same.
bool nightly(const QProcessEnvironment &environment)
{
    return environment.contains(u"PLASMA_AMBIENT_NIGHTLY"_s)
        || environment.value(u"SYSTEMD_EXEC_PID"_s)
        == QString::number(QCoreApplication::applicationPid());
}

// Whether get_state answers ok with `version` and ready within the health timeout.
bool healthy(const UpdaterConfig &config, QDBusConnection bus, const QString &version)
{
    const QDeadlineTimer deadline(config.healthTimeoutMs);
    while (true) {
        QDBusMessage call = QDBusMessage::createMethodCall(kService, kPath, kService, u"Execute"_s);
        const QJsonObject request { { u"command"_s, u"get_state"_s },
            { u"id"_s, u"update-"_s + QUuid::createUuid().toString(QUuid::WithoutBraces) } };
        call << QString::fromUtf8(QJsonDocument(request).toJson(QJsonDocument::Compact));
        const QDBusMessage reply = bus.call(call, QDBus::BlockWithGui, kCallTimeoutMs);
        const QJsonObject answer = reply.arguments().isEmpty()
            ? QJsonObject()
            : QJsonDocument::fromJson(reply.arguments().constFirst().toString().toUtf8()).object();
        const QJsonObject result = answer[u"result"_s].toObject();
        if (answer[u"ok"_s].toBool() && result[u"version"_s].toString() == version
            && result[u"ready"_s].toBool())
            return true;
        if (deadline.hasExpired())
            return false;
        QEventLoop wait;
        QTimer::singleShot(config.healthPollMs, &wait, &QEventLoop::quit);
        wait.exec();
    }
}

// Why a release that was switched to does not run yet, though nothing is wrong: without systemd
// nobody may be logged in, or nothing here starts services. Empty: it has to answer, because it was
// started or because nobody could say that it was not.
QString startsLater(const UpdaterConfig &config)
{
    const QString services = config.dataDir + u'/' + QLatin1String(kServicesFile);
    if (!QFileInfo::exists(services))
        return { };
    QProcess process;
    process.setProcessEnvironment(config.environment);
    process.start(
        config.suite, { u"service"_s, u"status"_s, u"plasma-ambient.service"_s, u"--json"_s });
    const bool ended = process.waitForFinished(config.suiteTimeoutMs);
    if (!ended)
        process.kill();
    process.waitForFinished();
    const SuiteUnit service
        = parseSuiteUnit(ended ? process.exitCode() : -1, process.readAllStandardOutput());
    if (service.installed && service.active == u"waiting"_s)
        return u"; it starts at the next login"_s;
    // Only where the installer wrote down that nobody runs it, and no suite says otherwise.
    if ((service.missing || !QFileInfo::exists(config.suite)) && startedByHand(readSmall(services)))
        return u"; it runs when Ambient is started again"_s;
    return { };
}

} // namespace

UpdaterConfig UpdaterConfig::fromEnvironment()
{
    UpdaterConfig config;
    config.environment = QProcessEnvironment::systemEnvironment();
    config.releases = QUrl(config.environment.value(u"PLASMA_AMBIENT_RELEASES"_s,
        u"https://github.com/Plasma-Bigscreen-Suite/plasma-ambient/releases"_s));
    config.dataDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + u"/plasma-ambient"_s;
    config.runningVersion = QStringLiteral(AMBIENT_VERSION);
    return config;
}

int runUpdate(const UpdaterConfig &config, QDBusConnection bus, QTextStream &out, QTextStream &err)
{
    // 0. Only an installed release updates itself.
    const QString current = QFileInfo(config.dataDir + u"/current"_s).symLinkTarget();
    const QString installed = QFileInfo(current).fileName();
    if (!isRelease(config.runningVersion) || !isRelease(installed)) {
        out << "plasma-ambient " << config.runningVersion
            << " was not installed by install.sh; it does not update itself.\n";
        return 0;
    }

    // What the last run did; a release it staged and could not switch to is switched to now,
    // without looking for a newer one (the network may not be up yet after a start or a wake).
    const QString memory = config.dataDir + u"/update.json"_s;
    const QString stateFile = config.dataDir + u'/' + QLatin1String(kUpdateStateFile);
    UpdateRecord record = parseUpdateRecord(readSmall(stateFile));
    record.checked = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    const auto finish = [&](int code, const QString &result) {
        record.result = result;
        if (record.staged.isEmpty())
            record.reason.clear();
        saveRecord(stateFile, record, err);
        return code;
    };
    QString tag = waitingRelease(record, installed, badTags(memory));
    if (!QFileInfo(config.dataDir + u"/releases/"_s + tag.mid(1) + u"/bin/plasma-ambient-service"_s)
            .isExecutable())
        tag.clear(); // nothing waits, or its files are gone: looked for again
    if (tag.isEmpty()) {
        record.staged.clear();
        // 1, 2. The latest release, unless it is not newer or failed before.
        QString error;
        tag = latestTag(config, error);
        if (tag.isEmpty()) {
            err << "plasma-ambient: cannot find the latest release: " << error << '\n';
            return finish(1, u"Could not find the latest release: "_s + error);
        }
        if (!isNewer(parseVersion(tag), parseVersion(installed)) || badTags(memory).contains(tag)) {
            // That it was built here is said as long as it is installed.
            const QString built = builtHere(current);
            out << "Plasma Ambient " << installed << " is up to date" << built << ".\n";
            return finish(0, u"Up to date (latest: %1)"_s.arg(tag) + built);
        }
        // Building it failed: not again every night, and no failure of this run.
        const QString unbuildable = failedBuildReason(
            readSmall(config.dataDir + u'/' + QLatin1String(kBuildFailedFile)), tag.mid(1));
        if (!unbuildable.isEmpty() && nightly(config.environment)) {
            const QString result = tag + u" cannot be installed here: "_s + unbuildable;
            out << "Staying on Plasma Ambient " << installed << ". " << result << '\n';
            return finish(0, result);
        }
    } else {
        out << "Plasma Ambient " << tag.mid(1) << " is staged; switching to it.\n";
    }
    const QString version = tag.mid(1);

    // 3. Stage it beside the running release.
    const QString target = config.dataDir + u"/releases/"_s + version;
    if (!QFileInfo(target + u"/bin/plasma-ambient-service"_s).isExecutable()) {
        QProcessEnvironment environment = config.environment;
        environment.insert(u"PLASMA_AMBIENT_VERSION"_s, tag);
        environment.insert(u"PLASMA_AMBIENT_RELEASES"_s, config.releases.toString());
        // Where the installer says why the release cannot be used here; a download that fails
        // leaves nothing there.
        const QTemporaryDir scratch;
        const QString report = scratch.filePath(u"report"_s);
        environment.insert(u"PLASMA_AMBIENT_REPORT"_s, report);
        if (runScript(config, current + u"/share/plasma-ambient/get.sh"_s, { u"--stage-only"_s },
                environment, out)
            != 0) {
            const QString why = QString::fromUtf8(readSmall(report)).simplified();
            const QString what = why.isEmpty() ? u"could not be downloaded"_s
                                               : u"cannot be installed here: "_s + why;
            err << "plasma-ambient: Plasma Ambient " << version << ' ' << what
                << (what.endsWith(u'.') ? " Nothing was switched.\n" : "; nothing was switched.\n");
            // A failed run is made again within the hour, for a network that is not up yet. What is
            // missing here is still missing then: the next night looks again.
            return finish(!why.isEmpty() && nightly(config.environment) ? 0 : 1, tag + u' ' + what);
        }
    }
    // A release that had to be built here took its time and this computer's tools: that is said.
    const QString built = builtHere(target);

    // 4. Switch only while nothing asked for is on screen.
    if (!maySwitch(bus)) {
        out << "Plasma Ambient " << version << " is ready; it will switch when Ambient is idle.\n";
        record.staged = tag;
        record.reason = QString::fromLatin1(kWaitReason);
        return finish(0, u"%1 is staged, %2%3"_s.arg(tag, record.reason, built));
    }
    record.staged.clear();

    // 5, 6. Switch with the new release's installer and check that it answers.
    if (runScript(config, target + u"/share/plasma-ambient/install.sh"_s,
            { u"--activate"_s, version }, config.environment, out)
        == 0) {
        const QString later = startsLater(config);
        if (!later.isEmpty() || healthy(config, bus, version)) {
            out << "Plasma Ambient is updated to " << version << later << built << ".\n";
            return finish(0, u"Updated to "_s + tag + later + built);
        }
    }

    // 7. Back to the release that worked, and do not try this one again.
    err << "plasma-ambient: Plasma Ambient " << version << " did not start; going back to "
        << installed << ".\n";
    if (runScript(config, current + u"/share/plasma-ambient/install.sh"_s,
            { u"--activate"_s, installed }, config.environment, out)
        != 0)
        err << "plasma-ambient: going back failed too; run get.sh again to repair the install.\n";
    rememberBad(memory, tag, err);
    return finish(1, u"%1 did not start; back to %2"_s.arg(tag, installed));
}

} // namespace ambient
