// Every request Ambient makes goes through here: one QNetworkAccessManager, a timeout, a size
// cap, the User-Agent, redirects only to https (or within the same origin; a request with headers
// only within its origin), TLS verification always on, and URLs redacted in logs.
#pragma once

#include <QByteArray>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QUrl>

#include <functional>

namespace ambient {

struct HttpRequest {
    HttpRequest(QUrl target = { }, QByteArray content = { })
        : url(std::move(target)), body(std::move(content))
    {
    }

    QUrl url;
    QByteArray body; // empty: GET; else POST with Content-Type application/json
    QList<QPair<QByteArray, QByteArray>> headers;
    int timeoutMs = 15000;
    qint64 maxBytes = 8 << 20;
    QString saveTo; // empty: the body is kept in memory; else written to this file
};

struct HttpReply {
    enum Kind { Ok, Network, Timeout, Http, TooLarge };
    Kind kind = Network;
    int status = 0;
    QByteArray body;
};

class HttpClient : public QObject {
    Q_OBJECT
public:
    explicit HttpClient(QObject *parent = nullptr);

    // `done` runs once, on the main thread, unless `context` is destroyed first.
    void send(
        const HttpRequest &request, QObject *context, std::function<void(const HttpReply &)> done);

    int inFlight() const { return m_inFlight; }

private:
    QNetworkAccessManager m_network;
    int m_inFlight = 0;
};

} // namespace ambient
