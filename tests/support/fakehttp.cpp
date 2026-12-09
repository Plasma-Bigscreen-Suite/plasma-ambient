#include "fakehttp.h"

#include <QFile>
#include <QPointer>
#include <QProcess>
#include <QSslKey>
#include <QSslServer>
#include <QSslSocket>
#include <QTcpSocket>
#include <QTimer>

namespace fake {

FakeHttp::FakeHttp(std::optional<QSslConfiguration> tls) : m_tls(tls.has_value())
{
    if (tls) {
        auto *server = new QSslServer(this);
        server->setSslConfiguration(*tls);
        m_server = server;
        connect(server, &QSslServer::pendingConnectionAvailable, this, [this] {
            while (m_server->hasPendingConnections())
                serve(m_server->nextPendingConnection());
        });
    } else {
        m_server = new QTcpServer(this);
        connect(m_server, &QTcpServer::newConnection, this, [this] {
            while (m_server->hasPendingConnections())
                serve(m_server->nextPendingConnection());
        });
    }
    m_server->listen(QHostAddress::LocalHost, 0);
}

QString FakeHttp::origin() const
{
    return QStringLiteral("%1://127.0.0.1:%2")
        .arg(m_tls ? QStringLiteral("https") : QStringLiteral("http"))
        .arg(m_server->serverPort());
}

QUrl FakeHttp::url(const QString &target) const
{
    return QUrl(origin() + target);
}

void FakeHttp::route(const QString &target, const Response &response)
{
    m_routes.insert(target, response);
}

void FakeHttp::setHandler(std::function<std::optional<Response>(const SeenRequest &)> handler)
{
    m_handler = std::move(handler);
}

int FakeHttp::count(const QByteArray &path) const
{
    int n = 0;
    for (const SeenRequest &request : requests)
        n += request.path() == path ? 1 : 0;
    return n;
}

void FakeHttp::serve(QTcpSocket *socket)
{
    auto buffer = std::make_shared<QByteArray>();
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer] {
        *buffer += socket->readAll();
        const qsizetype end = buffer->indexOf("\r\n\r\n");
        if (end < 0)
            return;
        SeenRequest request;
        const QList<QByteArray> lines = buffer->left(end).split('\n');
        const QList<QByteArray> first = lines.first().trimmed().split(' ');
        request.method = first.value(0);
        request.target = first.value(1);
        for (qsizetype i = 1; i < lines.size(); ++i) {
            const qsizetype colon = lines[i].indexOf(':');
            if (colon > 0)
                request.headers.insert(
                    lines[i].left(colon).trimmed().toLower(), lines[i].mid(colon + 1).trimmed());
        }
        const qsizetype length = request.headers.value("content-length", "0").toLongLong();
        if (buffer->size() < end + 4 + length)
            return;
        request.body = buffer->mid(end + 4, length);
        buffer->clear();
        requests.append(request);
        answer(socket, request);
    });
}

void FakeHttp::answer(QTcpSocket *socket, const SeenRequest &request)
{
    std::optional<Response> response = m_handler ? m_handler(request) : std::nullopt;
    if (!response) {
        const QString target = QString::fromUtf8(request.target);
        if (m_routes.contains(target))
            response = m_routes.value(target);
        else if (m_routes.contains(QString::fromUtf8(request.path())))
            response = m_routes.value(QString::fromUtf8(request.path()));
        else
            response = Response { 404, "not found" };
    }
    const Response r = *response;
    QPointer<QTcpSocket> guard(socket);
    QTimer::singleShot(r.delayMs, this, [guard, r] {
        if (!guard)
            return;
        if (r.drop) {
            guard->abort();
            return;
        }
        QByteArray text = "HTTP/1.1 " + QByteArray::number(r.status) + " X\r\n";
        text += "Content-Length: " + QByteArray::number(r.body.size()) + "\r\n";
        text += "Connection: close\r\n";
        for (const auto &[name, value] : r.headers)
            text += name + ": " + value + "\r\n";
        text += "\r\n" + r.body;
        guard->write(text);
        guard->disconnectFromHost();
    });
}

std::optional<QSslConfiguration> selfSignedTls(const QString &directory)
{
    const QString key = directory + QStringLiteral("/key.pem");
    const QString cert = directory + QStringLiteral("/cert.pem");
    QProcess openssl;
    openssl.start(QStringLiteral("openssl"),
        { QStringLiteral("req"), QStringLiteral("-x509"), QStringLiteral("-newkey"),
            QStringLiteral("rsa:2048"), QStringLiteral("-nodes"), QStringLiteral("-keyout"), key,
            QStringLiteral("-out"), cert, QStringLiteral("-days"), QStringLiteral("2"),
            QStringLiteral("-subj"), QStringLiteral("/CN=127.0.0.1"), QStringLiteral("-addext"),
            QStringLiteral("subjectAltName=IP:127.0.0.1,DNS:localhost") });
    if (!openssl.waitForFinished(60000) || openssl.exitCode() != 0)
        return std::nullopt;
    QFile keyFile(key);
    QFile certFile(cert);
    if (!keyFile.open(QIODevice::ReadOnly) || !certFile.open(QIODevice::ReadOnly))
        return std::nullopt;
    QSslConfiguration configuration = QSslConfiguration::defaultConfiguration();
    configuration.setPrivateKey(QSslKey(keyFile.readAll(), QSsl::Rsa));
    configuration.setLocalCertificate(QSslCertificate(certFile.readAll()));
    configuration.setPeerVerifyMode(QSslSocket::VerifyNone);
    return configuration;
}

} // namespace fake
