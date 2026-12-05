// The component control contract: request parsing, replies, the remembered request ids.
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace ambient {

inline constexpr int kProtocol = 1;
inline constexpr int kMaxRequestBytes = 16 * 1024;
inline constexpr int kRememberedReplies = 128;

enum class Error {
    InvalidRequest,
    Unsupported,
    NotReady,
    NotFound,
    Busy,
    Unavailable,
    Locked,
    Untrusted,
    Timeout,
    Internal,
};

QString errorCode(Error error);

struct Request {
    QString id;
    QString command;
    QJsonObject arguments;
};

struct ParsedRequest {
    bool ok = false;
    Request request;
    Error error = Error::InvalidRequest;
    QString message;
};

// Parses the text of an Execute call. The id is filled in whenever the text carried a usable one,
// also when the request is refused, so the reply can name it.
ParsedRequest parseRequest(const QByteArray &text);

QByteArray okReply(const QString &id, const QJsonObject &result);
QByteArray errorReply(const QString &id, Error error, const QString &message);

// The last replies by request id: a repeated id gets the first reply and nothing runs again.
class ReplyCache {
public:
    explicit ReplyCache(int capacity = kRememberedReplies);
    bool contains(const QString &id) const;
    QByteArray reply(const QString &id) const;
    void insert(const QString &id, const QByteArray &reply);

private:
    int m_capacity;
    QStringList m_order;
    QHash<QString, QByteArray> m_replies;
};

} // namespace ambient
