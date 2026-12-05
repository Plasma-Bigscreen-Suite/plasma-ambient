#include "protocol.h"

#include <QJsonDocument>
#include <QJsonParseError>

namespace ambient {

QString errorCode(Error error)
{
    static const char *const names[] = {
        "invalid_request",
        "unsupported",
        "not_ready",
        "not_found",
        "busy",
        "unavailable",
        "locked",
        "untrusted",
        "timeout",
        "internal",
    };
    return QString::fromLatin1(names[static_cast<int>(error)]);
}

ParsedRequest parseRequest(const QByteArray &text)
{
    ParsedRequest parsed;
    if (text.size() > kMaxRequestBytes) {
        parsed.message = QStringLiteral("the request is larger than 16 KiB");
        return parsed;
    }
    QJsonParseError problem;
    const QJsonDocument document = QJsonDocument::fromJson(text, &problem);
    if (!document.isObject()) {
        parsed.message = QStringLiteral("the request is not a JSON object");
        return parsed;
    }
    QJsonObject object = document.object();
    const QJsonValue id = object.take(QLatin1String("id"));
    if (!id.isString() || id.toString().isEmpty() || id.toString().size() > 128) {
        parsed.message = QStringLiteral("id must be a string of 1 to 128 characters");
        return parsed;
    }
    parsed.request.id = id.toString();
    const QJsonValue command = object.take(QLatin1String("command"));
    if (!command.isString() || command.toString().isEmpty()) {
        parsed.message = QStringLiteral("command must be a string");
        return parsed;
    }
    parsed.request.command = command.toString();
    parsed.request.arguments = object;
    parsed.ok = true;
    return parsed;
}

namespace {

QByteArray reply(const QString &id, bool ok, const char *field, const QJsonObject &value)
{
    QJsonObject object;
    object.insert(QLatin1String("id"), id);
    object.insert(QLatin1String("ok"), ok);
    object.insert(QLatin1String(field), value);
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

} // namespace

QByteArray okReply(const QString &id, const QJsonObject &result)
{
    return reply(id, true, "result", result);
}

QByteArray errorReply(const QString &id, Error error, const QString &message)
{
    QJsonObject detail;
    detail.insert(QLatin1String("code"), errorCode(error));
    detail.insert(QLatin1String("message"), message);
    return reply(id, false, "error", detail);
}

ReplyCache::ReplyCache(int capacity) : m_capacity(capacity) { }

bool ReplyCache::contains(const QString &id) const
{
    return m_replies.contains(id);
}

QByteArray ReplyCache::reply(const QString &id) const
{
    return m_replies.value(id);
}

void ReplyCache::insert(const QString &id, const QByteArray &reply)
{
    if (m_replies.contains(id))
        return;
    m_replies.insert(id, reply);
    m_order.append(id);
    while (m_order.size() > m_capacity)
        m_replies.remove(m_order.takeFirst());
}

} // namespace ambient
