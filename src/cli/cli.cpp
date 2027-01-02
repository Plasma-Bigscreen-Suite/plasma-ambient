#include "cli.h"

#include "cliargs.h"
#include "updaterecord.h"

#include <QDBusMessage>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUuid>

namespace ambient {

namespace {

using namespace Qt::StringLiterals;

const auto kService = u"org.bigscreen.Ambient"_s;
const auto kPath = u"/org/bigscreen/Ambient"_s;
// The contract asks clients to wait at least 1.5 s; the service answers at once. Calls keep the
// event loop running while they wait (BlockWithGui), which costs nothing here and lets a test
// serve the call from the same process.
constexpr int kTimeoutMs = 5000;

int unreachable(QTextStream &err, const QDBusMessage &reply)
{
    err << "plasma-ambient: the Ambient service did not answer (" << reply.errorName()
        << "); is plasma-ambient-service running?\n";
    return kCliUnreachable;
}

// Why the release `version` was built on this computer; empty when it was not.
QString builtHere(const QString &version)
{
    QFile why(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + u"/plasma-ambient/releases/"_s + version + u'/' + QLatin1String(kBuiltHereFile));
    return why.open(QIODevice::ReadOnly) ? QString::fromUtf8(why.read(64 * 1024)).simplified()
                                         : QString();
}

int execute(QJsonObject request, QDBusConnection bus, QTextStream &out, QTextStream &err)
{
    request.insert(u"id"_s, u"cli-"_s + QUuid::createUuid().toString(QUuid::WithoutBraces));
    QDBusMessage call = QDBusMessage::createMethodCall(kService, kPath, kService, u"Execute"_s);
    call << QString::fromUtf8(QJsonDocument(request).toJson(QJsonDocument::Compact));
    const QDBusMessage reply = bus.call(call, QDBus::BlockWithGui, kTimeoutMs);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return unreachable(err, reply);
    const QString text = reply.arguments().constFirst().toString();
    const QJsonObject answer = QJsonDocument::fromJson(text.toUtf8()).object();
    const QString version = answer["result"_L1]["version"_L1].toString();
    const bool state = request.value("command"_L1).toString() == "get_state"_L1;
    out << (state && !version.isEmpty() ? withBuiltHere(text, builtHere(version)) : text) << '\n';
    return answer.value(u"ok"_s).toBool() ? kCliOk : kCliErrorReply;
}

int openSettings(QDBusConnection bus, QTextStream &err)
{
    const QDBusMessage call = QDBusMessage::createMethodCall(
        kService, kPath, u"org.bigscreen.Ambient.Local"_s, u"OpenSettings"_s);
    const QDBusMessage reply = bus.call(call, QDBus::BlockWithGui, kTimeoutMs);
    if (reply.errorName() == u"org.bigscreen.Ambient.Error.Locked"_s) {
        err << "plasma-ambient: the session is locked\n";
        return kCliErrorReply;
    }
    if (reply.type() != QDBusMessage::ReplyMessage)
        return unreachable(err, reply);
    return kCliOk;
}

} // namespace

int runCli(const QStringList &arguments, QDBusConnection bus, QTextStream &out, QTextStream &err,
    const UpdateCommand &update)
{
    const Invocation invocation = parseCommandLine(arguments);
    switch (invocation.action) {
    case Invocation::Action::Execute:
        return execute(invocation.request, bus, out, err);
    case Invocation::Action::Settings:
        return openSettings(bus, err);
    case Invocation::Action::Update:
        return update(out, err);
    case Invocation::Action::Version:
        out << "plasma-ambient " << AMBIENT_VERSION << '\n';
        return kCliOk;
    case Invocation::Action::Help:
        out << usage();
        return kCliOk;
    case Invocation::Action::Invalid:
        break;
    }
    err << "plasma-ambient: " << invocation.error << "\n\n" << usage();
    return kCliUsage;
}

} // namespace ambient
