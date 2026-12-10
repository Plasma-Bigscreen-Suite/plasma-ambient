// Streams motion scenery to the player through memory only. The player (Qt Multimedia) reads
// http://127.0.0.1:<port>/<random token>; the relay fetches the footage from its host with
// Ambient's User-Agent, TLS verification on and redirects only to the allowed origins, and keeps
// it in memory: a loop of the footage is played from memory, not fetched again, and nothing is
// ever written to disk. Closing a stream (the session ends, the preview is left, the service
// stops) frees it.
//
// A stream is read once from start to end (the fill), at most kRelayBitsPerSecond, as Wikimedia's
// robot policy asks. A request the fill has not reached yet waits for it, unless it starts far
// ahead (the index at a WebM file's end): that part is fetched by itself with a Range request.
// Footage larger than kMaxRelayBuffer is not kept: every request is passed on with its range.
#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <memory>

class QNetworkReply;
class QTcpServer;
class QTcpSocket;

namespace ambient {

inline constexpr qint64 kMaxRelayBuffer = 512LL << 20;
inline constexpr double kRelayBitsPerSecond = 25e6;
// A request starting this far past the fill is fetched by itself.
inline constexpr qint64 kRelayAheadBytes = 4LL << 20;

// Whether `reply` answered with a redirect that is being followed: its status is the redirect's
// until the next answer comes, and that is not a failure.
bool redirecting(const QNetworkReply *reply);

class StreamRelay : public QObject {
    Q_OBJECT
public:
    // `origins`: where footage may come from (and redirects go to). `bitsPerSecond` limits the
    // fetching; tests raise it.
    explicit StreamRelay(const QStringList &origins, double bitsPerSecond = kRelayBitsPerSecond,
        QObject *parent = nullptr);
    ~StreamRelay() override;

    // Starts relaying `upstream`, `bytes` long (0: unknown). Returns the URL the player reads,
    // empty when the URL is not allowed or the local listener cannot start.
    QUrl open(const QUrl &upstream, qint64 bytes);
    // Ends a stream: its fetches stop, its readers are disconnected and its memory is freed.
    void close(const QUrl &local);
    void closeAll();

    int streams() const { return int(m_streams.size()); }
    // The bytes held in memory now, over every stream.
    qint64 bufferedBytes() const;
    // How much of a stream the fill has read (for tests and logs).
    qint64 filled(const QUrl &local) const;

Q_SIGNALS:
    // A stream's footage cannot be fetched: the host failed, refused or sent another size.
    void failed(const QUrl &local);

private:
    struct Reader;
    struct Stream;

    bool listen();
    void accept();
    void readRequest(QTcpSocket *socket);
    void serve(Stream &stream, Reader &reader);
    void tick();
    void pump();
    void startFill(Stream &stream);
    void fillReady(Stream &stream);
    void finishFill(Stream &stream);
    void fail(Stream &stream);
    void passThrough(Stream &stream, Reader &reader);
    void dropReader(QTcpSocket *socket);
    Stream *streamOf(QTcpSocket *socket);
    QNetworkReply *fetch(const QUrl &url, qint64 from);
    bool budget(qint64 *bytes);

    QStringList m_origins;
    double m_bytesPerTick;
    QNetworkAccessManager m_network;
    QTcpServer *m_server = nullptr;
    QHash<QString, std::shared_ptr<Stream>> m_streams; // by token
    QHash<QTcpSocket *, QByteArray> m_requests; // what a connection sent before its request ended
    QTimer m_tick;
    qint64 m_allowance = 0;
};

} // namespace ambient
