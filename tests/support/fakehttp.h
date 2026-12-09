// A small HTTP/1.1 server on 127.0.0.1 and an ephemeral port: canned or computed responses,
// delays, dropped connections, an optional TLS listener, and a record of every request.
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPair>
#include <QSslConfiguration>
#include <QTcpServer>
#include <QUrl>

#include <functional>
#include <optional>

namespace fake {

struct SeenRequest {
    QByteArray method;
    QByteArray target; // path and query, as sent
    QHash<QByteArray, QByteArray> headers; // names in lower case
    QByteArray body;
    QByteArray path() const { return target.split('?').first(); }
};

struct Response {
    int status = 200;
    QByteArray body;
    QList<QPair<QByteArray, QByteArray>> headers;
    int delayMs = 0;
    bool drop = false; // close the connection without answering
};

class FakeHttp : public QObject {
    Q_OBJECT
public:
    // With a TLS configuration the server speaks https only.
    explicit FakeHttp(std::optional<QSslConfiguration> tls = std::nullopt);

    QString origin() const;
    QUrl url(const QString &target) const;

    // A response for an exact target (path and query), or for a path whatever the query.
    void route(const QString &target, const Response &response);
    // Called first for every request; nullopt falls through to the routes, then 404.
    void setHandler(std::function<std::optional<Response>(const SeenRequest &)> handler);

    QList<SeenRequest> requests;
    int count(const QByteArray &path) const;

private:
    void serve(class QTcpSocket *socket);
    void answer(QTcpSocket *socket, const SeenRequest &request);

    QTcpServer *m_server;
    bool m_tls;
    QHash<QString, Response> m_routes;
    std::function<std::optional<Response>(const SeenRequest &)> m_handler;
};

// A throwaway self-signed certificate for 127.0.0.1 and localhost, made with the openssl tool. Empty when the
// tool is missing.
std::optional<QSslConfiguration> selfSignedTls(const QString &directory);

} // namespace fake
