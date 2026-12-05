#include "commands.h"

#include <QRegularExpression>
#include <QUrl>

namespace ambient {

using namespace Qt::StringLiterals;

QStringList commandNames()
{
    return { u"start"_s, u"stop"_s, u"next"_s, u"configure"_s, u"get_state"_s };
}

CommandCheck checkCommand(const Request &request)
{
    if (!commandNames().contains(request.command))
        return { false, Error::Unsupported, u"unknown command"_s };
    if (request.command == "configure"_L1)
        return { };
    QJsonObject arguments = request.arguments;
    if (request.command == "start"_L1 && arguments.contains("reason"_L1)) {
        static const QRegularExpression reason(u"^[a-z_]{1,32}$"_s);
        const QJsonValue value = arguments.take("reason"_L1);
        if (!value.isString() || !reason.match(value.toString()).hasMatch())
            return { false, Error::InvalidRequest, u"reason must match [a-z_]{1,32}"_s };
    }
    if (!arguments.isEmpty())
        return { false, Error::InvalidRequest,
            u"unknown argument: "_s + arguments.keys().constFirst().left(64) };
    return { };
}

QString redactUrl(const QString &url)
{
    const QUrl parsed(url);
    if (!parsed.isValid() || parsed.host().isEmpty())
        return u"<address>"_s;
    QString text = parsed.scheme() + u"://"_s + parsed.host();
    if (parsed.port() != -1)
        text += u':' + QString::number(parsed.port());
    return text + u"/…"_s;
}

bool Version::valid() const
{
    return major >= 0;
}

Version parseVersion(const QString &text)
{
    static const QRegularExpression shape(
        u"^v?(\\d{1,6})\\.(\\d{1,6})\\.(\\d{1,6})(?:[-+.].*)?$"_s);
    const QRegularExpressionMatch match = shape.match(text.trimmed());
    if (!match.hasMatch())
        return { };
    return { match.captured(1).toInt(), match.captured(2).toInt(), match.captured(3).toInt() };
}

bool isNewer(const Version &candidate, const Version &installed)
{
    if (!candidate.valid() || !installed.valid())
        return false;
    if (candidate.major != installed.major)
        return candidate.major > installed.major;
    if (candidate.minor != installed.minor)
        return candidate.minor > installed.minor;
    return candidate.patch > installed.patch;
}

} // namespace ambient
