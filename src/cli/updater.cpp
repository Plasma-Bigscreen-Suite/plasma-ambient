#include "updater.h"

#include "commands.h"

#include <QDBusMessage>
#include <QDBusVariant>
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

    // 1, 2. The latest release, unless it is not newer or failed before.
    QString error;
    const QString tag = latestTag(config, error);
    if (tag.isEmpty()) {
        err << "plasma-ambient: cannot find the latest release: " << error << '\n';
        return 1;
    }
    const QString version = tag.mid(1);
    const QString memory = config.dataDir + u"/update.json"_s;
    if (!isNewer(parseVersion(version), parseVersion(installed)) || badTags(memory).contains(tag)) {
        out << "Plasma Ambient " << installed << " is up to date.\n";
        return 0;
    }

    // 3. Stage it beside the running release.
    const QString target = config.dataDir + u"/releases/"_s + version;
    if (!QFileInfo(target + u"/bin/plasma-ambient-service"_s).isExecutable()) {
        QProcessEnvironment environment = config.environment;
        environment.insert(u"PLASMA_AMBIENT_VERSION"_s, tag);
        environment.insert(u"PLASMA_AMBIENT_RELEASES"_s, config.releases.toString());
        if (runScript(config, current + u"/share/plasma-ambient/get.sh"_s, { u"--stage-only"_s },
                environment, out)
            != 0) {
            err << "plasma-ambient: Plasma Ambient " << version
                << " could not be downloaded; nothing was switched.\n";
            return 1;
        }
    }

    // 4. Switch only while nothing is on screen.
    if (ambientState(bus) != u"idle"_s) {
        out << "Plasma Ambient " << version << " is ready; it will switch when Ambient is idle.\n";
        return 0;
    }

    // 5, 6. Switch with the new release's installer and check that it answers.
    if (runScript(config, target + u"/share/plasma-ambient/install.sh"_s,
            { u"--activate"_s, version }, config.environment, out)
            == 0
        && healthy(config, bus, version)) {
        out << "Plasma Ambient is updated to " << version << ".\n";
        return 0;
    }

    // 7. Back to the release that worked, and do not try this one again.
    err << "plasma-ambient: Plasma Ambient " << version << " did not start; going back to "
        << installed << ".\n";
    if (runScript(config, current + u"/share/plasma-ambient/install.sh"_s,
            { u"--activate"_s, installed }, config.environment, out)
        != 0)
        err << "plasma-ambient: going back failed too; run get.sh again to repair the install.\n";
    rememberBad(memory, tag, err);
    return 1;
}

} // namespace ambient
