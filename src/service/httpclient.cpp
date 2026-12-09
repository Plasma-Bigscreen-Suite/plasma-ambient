#include "httpclient.h"

#include "commands.h"
#include "scenic.h"

#include <QFile>
#include <QLoggingCategory>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QTimer>

#include <memory>

Q_LOGGING_CATEGORY(lcHttp, "ambient.http")

namespace ambient {

namespace {

bool sameOrigin(const QUrl &a, const QUrl &b)
{
    return a.scheme() == b.scheme() && a.host() == b.host() && a.port() == b.port();
}

// The state of one request while it runs.
struct Transfer {
    HttpRequest request;
    std::function<void(const HttpReply &)> done;
    QPointer<QObject> context;
    std::unique_ptr<QSaveFile> file;
    QByteArray body;
    qint64 received = 0;
    HttpReply::Kind failure = HttpReply::Ok;
};

} // namespace

HttpClient::HttpClient(QObject *parent) : QObject(parent)
{
    m_network.setRedirectPolicy(QNetworkRequest::UserVerifiedRedirectPolicy);
}

void HttpClient::send(
    const HttpRequest &request, QObject *context, std::function<void(const HttpReply &)> done)
{
    auto transfer = std::make_shared<Transfer>();
    transfer->request = request;
    transfer->done = std::move(done);
    transfer->context = context;

    if (!request.saveTo.isEmpty()) {
        transfer->file = std::make_unique<QSaveFile>(request.saveTo);
        if (!transfer->file->open(QIODevice::WriteOnly)
            || !transfer->file->setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
            qCWarning(lcHttp).noquote() << "cannot write" << request.saveTo;
            QTimer::singleShot(0, context, [transfer] { transfer->done(HttpReply { }); });
            return;
        }
    }

    QNetworkRequest message(request.url);
    message.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    for (const auto &[name, value] : request.headers)
        message.setRawHeader(name, value);
    QNetworkReply *reply;
    if (request.body.isEmpty()) {
        reply = m_network.get(message);
    } else {
        message.setHeader(
            QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/json"));
        reply = m_network.post(message, request.body);
    }
    ++m_inFlight;
    qCDebug(lcHttp).noquote() << (request.body.isEmpty() ? "GET" : "POST")
                              << redactUrl(request.url.toString());

    auto *timer = new QTimer(reply);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, reply, [transfer, reply] {
        transfer->failure = HttpReply::Timeout;
        reply->abort();
    });
    timer->start(request.timeoutMs);

    connect(reply, &QNetworkReply::redirected, reply, [transfer, reply](const QUrl &target) {
        // The request's headers (the Immich key) go along to the target, so a request that
        // carries any stays in its origin, but for http to https on the host's standard port.
        const QUrl &from = transfer->request.url;
        const bool upgrade = from.scheme() == QLatin1String("http") && target.host() == from.host()
            && target.port(443) == 443;
        const bool toHttps = target.scheme() == QLatin1String("https")
            && (transfer->request.headers.isEmpty() || upgrade);
        if (toHttps || sameOrigin(target, from)) {
            Q_EMIT reply->redirectAllowed();
            return;
        }
        qCWarning(lcHttp).noquote() << "refused a redirect to" << redactUrl(target.toString());
        reply->abort();
    });

    connect(reply, &QNetworkReply::readyRead, reply, [transfer, reply] {
        const QByteArray chunk = reply->readAll();
        transfer->received += chunk.size();
        if (transfer->received > transfer->request.maxBytes) {
            transfer->failure = HttpReply::TooLarge;
            reply->abort();
            return;
        }
        if (transfer->file)
            transfer->file->write(chunk);
        else
            transfer->body += chunk;
    });

    connect(reply, &QNetworkReply::finished, this, [this, transfer, reply] {
        reply->deleteLater();
        --m_inFlight;
        HttpReply result;
        result.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (transfer->failure != HttpReply::Ok)
            result.kind = transfer->failure;
        else if (reply->error() == QNetworkReply::NoError)
            result.kind = HttpReply::Ok;
        else if (result.status >= 400)
            result.kind = HttpReply::Http;
        else
            result.kind = HttpReply::Network;
        if (result.kind == HttpReply::Ok && transfer->file && !transfer->file->commit())
            result.kind = HttpReply::Network;
        if (result.kind != HttpReply::Ok) {
            qCInfo(lcHttp).noquote() << redactUrl(transfer->request.url.toString())
                                     << "failed:" << result.kind << result.status;
        }
        result.body = transfer->body;
        // A file not committed is discarded with the QSaveFile: no partial file is left.
        transfer->file.reset();
        if (transfer->context)
            transfer->done(result);
    });
}

} // namespace ambient
