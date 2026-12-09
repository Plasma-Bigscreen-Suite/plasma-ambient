#include "streamrelay.h"

#include "commands.h"
#include "endpoints.h"
#include "scenic.h"

#include <QHostAddress>
#include <QLoggingCategory>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>

#include <algorithm>

Q_LOGGING_CATEGORY(lcRelay, "ambient.relay")

namespace ambient {

using namespace Qt::StringLiterals;

namespace {

constexpr int kTickMs = 50;
constexpr qint64 kMaxHeaderBytes = 8192;
constexpr qint64 kSocketBacklog = 2LL << 20;

QByteArray head(int status, const QByteArray &reason, const QList<QByteArray> &headers)
{
    QByteArray text = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reason + "\r\n";
    for (const QByteArray &header : headers)
        text += header + "\r\n";
    return text + "Connection: close\r\n\r\n";
}

} // namespace

bool redirecting(const QNetworkReply *reply)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    return status >= 300 && status < 400 && !reply->isFinished();
}

struct StreamRelay::Reader {
    QPointer<QTcpSocket> socket;
    qint64 pos = 0; // the next byte to send
    qint64 to = 0; // the last byte to send
    qint64 from = 0; // where its own fetch started
    // Its own fetch, when it reads far ahead or nothing is kept.
    QPointer<QNetworkReply> pass;
    bool passing = false;
};

struct StreamRelay::Stream {
    QString token;
    QUrl upstream;
    QUrl local;
    qint64 bytes = 0;
    bool keep = false; // the footage is kept in memory
    QByteArray data;
    QPointer<QNetworkReply> fill;
    bool failed = false;
    QList<std::shared_ptr<Reader>> readers;
};

StreamRelay::StreamRelay(const QStringList &origins, double bitsPerSecond, QObject *parent)
    : QObject(parent), m_origins(origins), m_bytesPerTick(bitsPerSecond / 8 * kTickMs / 1000)
{
    m_network.setRedirectPolicy(QNetworkRequest::UserVerifiedRedirectPolicy);
    m_tick.setInterval(kTickMs);
    connect(&m_tick, &QTimer::timeout, this, &StreamRelay::tick);
}

StreamRelay::~StreamRelay()
{
    closeAll();
}

bool StreamRelay::listen()
{
    if (m_server)
        return true;
    auto *server = new QTcpServer(this);
    if (!server->listen(QHostAddress::LocalHost, 0)) {
        qCWarning(lcRelay) << "cannot listen on the loopback interface";
        delete server;
        return false;
    }
    m_server = server;
    connect(m_server, &QTcpServer::newConnection, this, &StreamRelay::accept);
    return true;
}

QUrl StreamRelay::open(const QUrl &upstream, qint64 bytes)
{
    if (!downloadAllowed(upstream, m_origins) || bytes <= 0 || !listen())
        return { };
    quint32 random[4];
    QRandomGenerator::system()->fillRange(random);
    QString token;
    for (const quint32 part : random)
        token += u"%1"_s.arg(part, 8, 16, QLatin1Char('0'));
    auto stream = std::make_shared<Stream>();
    stream->token = token;
    stream->upstream = upstream;
    stream->bytes = bytes;
    stream->keep = bytes <= kMaxRelayBuffer;
    stream->local = QUrl(u"http://127.0.0.1:%1/%2.webm"_s.arg(m_server->serverPort()).arg(token));
    m_streams.insert(token, stream);
    if (stream->keep) {
        stream->data.reserve(bytes);
        startFill(*stream);
    }
    m_tick.start();
    qCInfo(lcRelay).noquote() << "streaming" << redactUrl(upstream.toString()) << bytes << "bytes"
                              << (stream->keep ? "through memory" : "passed through");
    return stream->local;
}

void StreamRelay::close(const QUrl &local)
{
    const QString token = local.path().mid(1).section(u'.', 0, 0);
    const std::shared_ptr<Stream> stream = m_streams.take(token);
    if (!stream)
        return;
    if (stream->fill) {
        stream->fill->abort();
        stream->fill->deleteLater();
    }
    for (const std::shared_ptr<Reader> &reader : std::as_const(stream->readers)) {
        if (reader->pass) {
            reader->pass->abort();
            reader->pass->deleteLater();
        }
        if (reader->socket)
            reader->socket->abort();
    }
    stream->readers.clear();
    if (m_streams.isEmpty())
        m_tick.stop();
}

void StreamRelay::closeAll()
{
    for (const QString &token : m_streams.keys())
        close(m_streams.value(token)->local);
}

qint64 StreamRelay::bufferedBytes() const
{
    qint64 total = 0;
    for (const std::shared_ptr<Stream> &stream : m_streams)
        total += stream->data.size();
    return total;
}

qint64 StreamRelay::filled(const QUrl &local) const
{
    const std::shared_ptr<Stream> stream = m_streams.value(local.path().mid(1).section(u'.', 0, 0));
    return stream ? stream->data.size() : 0;
}

QNetworkReply *StreamRelay::fetch(const QUrl &url, qint64 from)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    if (from > 0)
        request.setRawHeader("Range", "bytes=" + QByteArray::number(from) + '-');
    QNetworkReply *reply = m_network.get(request);
    // TCP pushes back once this much waits: the tick reads at the allowed rate.
    reply->setReadBufferSize(1 << 20);
    connect(reply, &QNetworkReply::redirected, reply, [this, reply](const QUrl &target) {
        if (downloadAllowed(target, m_origins)) {
            Q_EMIT reply->redirectAllowed();
            return;
        }
        qCWarning(lcRelay).noquote() << "refused a redirect to" << redactUrl(target.toString());
        reply->abort();
    });
    return reply;
}

void StreamRelay::startFill(Stream &stream)
{
    stream.fill = fetch(stream.upstream, 0);
    const QString token = stream.token;
    connect(stream.fill, &QNetworkReply::finished, this, [this, token] {
        const std::shared_ptr<Stream> stream = m_streams.value(token);
        if (stream)
            fillReady(*stream);
    });
}

bool StreamRelay::budget(qint64 *bytes)
{
    *bytes = std::min(*bytes, m_allowance);
    m_allowance -= *bytes;
    return *bytes > 0;
}

void StreamRelay::fillReady(Stream &stream)
{
    QNetworkReply *fill = stream.fill;
    if (!fill)
        return;
    const int status = fill->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (redirecting(fill))
        return;
    if (status != 0 && status != 200) {
        qCInfo(lcRelay) << "the host answered" << status;
        finishFill(stream);
        return;
    }
    qint64 wanted = fill->bytesAvailable();
    if (budget(&wanted))
        stream.data += fill->read(wanted);
    if (stream.data.size() > stream.bytes) {
        qCInfo(lcRelay) << "the host sent more than the catalogue says";
        finishFill(stream);
    } else if (fill->isFinished() && fill->bytesAvailable() == 0) {
        finishFill(stream);
    }
}

// The fill is over: all of it read, or not.
void StreamRelay::finishFill(Stream &stream)
{
    QNetworkReply *fill = stream.fill;
    stream.fill.clear();
    const bool ok = fill->isFinished() && fill->error() == QNetworkReply::NoError
        && stream.data.size() == stream.bytes;
    fill->abort();
    fill->deleteLater();
    if (!ok)
        fail(stream);
}

// Called once: only the fill fails a stream, and it ends with this.
void StreamRelay::fail(Stream &stream)
{
    stream.failed = true;
    stream.data = QByteArray();
    qCInfo(lcRelay).noquote() << "the footage cannot be fetched:"
                              << redactUrl(stream.upstream.toString());
    for (const std::shared_ptr<Reader> &reader : std::as_const(stream.readers)) {
        if (reader->socket)
            reader->socket->abort();
    }
    Q_EMIT failed(stream.local);
}

void StreamRelay::accept()
{
    while (QTcpSocket *socket = m_server->nextPendingConnection()) {
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { readRequest(socket); });
        // Room to write again: the readers go on without waiting for the tick.
        connect(socket, &QTcpSocket::bytesWritten, this, &StreamRelay::pump);
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] { dropReader(socket); });
    }
}

StreamRelay::Stream *StreamRelay::streamOf(QTcpSocket *socket)
{
    for (const std::shared_ptr<Stream> &stream : std::as_const(m_streams)) {
        for (const std::shared_ptr<Reader> &reader : std::as_const(stream->readers)) {
            if (reader->socket == socket)
                return stream.get();
        }
    }
    return nullptr;
}

void StreamRelay::dropReader(QTcpSocket *socket)
{
    socket->deleteLater();
    m_requests.remove(socket);
    Stream *stream = streamOf(socket);
    if (!stream)
        return;
    stream->readers.removeIf([socket](const std::shared_ptr<Reader> &reader) {
        if (reader->socket != socket)
            return false;
        if (reader->pass) {
            reader->pass->abort();
            reader->pass->deleteLater();
        }
        return true;
    });
}

void StreamRelay::readRequest(QTcpSocket *socket)
{
    QByteArray &buffer = m_requests[socket];
    if (streamOf(socket)) {
        socket->readAll(); // one request per connection; anything after it is ignored
        return;
    }
    buffer += socket->readAll();
    const qsizetype end = buffer.indexOf("\r\n\r\n");
    if (end < 0) {
        if (buffer.size() > kMaxHeaderBytes)
            socket->abort();
        return;
    }
    const QList<QByteArray> lines = buffer.left(end).split('\n');
    buffer.clear();
    const QList<QByteArray> words = lines.first().trimmed().split(' ');
    const QString token = words.size() == 3
        ? QString::fromLatin1(words.at(1)).mid(1).section(u'.', 0, 0)
        : QString();
    const std::shared_ptr<Stream> stream = m_streams.value(token);
    if (words.value(0) != "GET" || !stream || stream->failed) {
        socket->write(head(
            stream ? 502 : 404, stream ? "Bad Gateway" : "Not Found", { "Content-Length: 0" }));
        socket->disconnectFromHost();
        return;
    }
    static const QRegularExpression range(
        u"^range:\\s*bytes=(\\d+)-(\\d*)\\s*$"_s, QRegularExpression::CaseInsensitiveOption);
    auto reader = std::make_shared<Reader>();
    reader->socket = socket;
    reader->to = stream->bytes - 1;
    bool ranged = false;
    for (const QByteArray &line : lines) {
        const QRegularExpressionMatch match = range.match(QString::fromLatin1(line.trimmed()));
        if (match.hasMatch()) {
            ranged = true;
            reader->pos = match.captured(1).toLongLong();
            if (!match.captured(2).isEmpty())
                reader->to = std::min(reader->to, match.captured(2).toLongLong());
        }
    }
    const QByteArray type = "Content-Type: video/webm";
    if (reader->pos > reader->to) {
        socket->write(head(416, "Range Not Satisfiable",
            { "Content-Range: bytes */" + QByteArray::number(stream->bytes),
                "Content-Length: 0" }));
        socket->disconnectFromHost();
        return;
    }
    const QByteArray length = "Content-Length: " + QByteArray::number(reader->to - reader->pos + 1);
    if (ranged) {
        socket->write(head(206, "Partial Content",
            { type, "Accept-Ranges: bytes", length,
                "Content-Range: bytes " + QByteArray::number(reader->pos) + '-'
                    + QByteArray::number(reader->to) + '/' + QByteArray::number(stream->bytes) }));
    } else {
        socket->write(head(200, "OK", { type, "Accept-Ranges: bytes", length }));
    }
    stream->readers.append(reader);
    // Nothing kept, or far past what the fill has: fetched by itself.
    if (!stream->keep || reader->pos >= stream->data.size() + kRelayAheadBytes)
        passThrough(*stream, *reader);
    serve(*stream, *reader);
}

void StreamRelay::passThrough(Stream &stream, Reader &reader)
{
    reader.from = reader.pos;
    reader.pass = fetch(stream.upstream, reader.pos);
    reader.passing = true;
    connect(reader.pass, &QNetworkReply::finished, this, &StreamRelay::pump);
}

void StreamRelay::serve(Stream &stream, Reader &reader)
{
    QTcpSocket *socket = reader.socket;
    if (reader.passing) {
        QNetworkReply *pass = reader.pass;
        if (redirecting(pass))
            return;
        const int status = pass->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // Another range than asked, or a fetch that ended (failed, or short) with nothing left
        // to send: the reader is ended; the player asks again or fails.
        const bool wrong = status != 0 && status != 206 && !(status == 200 && reader.from == 0);
        if (wrong || (pass->isFinished() && pass->bytesAvailable() == 0)) {
            socket->disconnectFromHost();
            return;
        }
        qint64 wanted = std::min(pass->bytesAvailable(), kSocketBacklog - socket->bytesToWrite());
        wanted = std::min(wanted, reader.to - reader.pos + 1);
        if (budget(&wanted)) {
            const QByteArray chunk = pass->read(wanted);
            socket->write(chunk);
            reader.pos += chunk.size();
        }
    } else {
        const qint64 end = std::min<qint64>(stream.data.size(), reader.to + 1);
        const qint64 room = kSocketBacklog - socket->bytesToWrite();
        const qint64 count = std::min(end - reader.pos, room);
        if (count > 0) {
            socket->write(stream.data.constData() + reader.pos, count);
            reader.pos += count;
        }
    }
    if (reader.pos > reader.to)
        socket->disconnectFromHost();
}

// Each tick allows the next share of the rate (at most a second's worth saved up).
void StreamRelay::tick()
{
    m_allowance = std::min(m_allowance + qint64(m_bytesPerTick), qint64(m_bytesPerTick * 20));
    pump();
}

void StreamRelay::pump()
{
    const QList<std::shared_ptr<Stream>> streams = m_streams.values();
    for (const std::shared_ptr<Stream> &stream : streams) {
        fillReady(*stream);
        const QList<std::shared_ptr<Reader>> readers = stream->readers;
        for (const std::shared_ptr<Reader> &reader : readers) {
            if (reader->socket && reader->socket->state() == QAbstractSocket::ConnectedState)
                serve(*stream, *reader);
        }
    }
}

} // namespace ambient
