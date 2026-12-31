#include "fakehttp.h"
#include "rangedfile.h"
#include "scenic.h"
#include "streamrelay.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include <sys/resource.h>
#include <unistd.h>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

constexpr double kFast = 4e9; // bits a second: no test waits for the rate

struct Got {
    int status = 0;
    QByteArray body;
    QByteArray contentRange;
    qint64 announced = 0; // Content-Length

    // Ended before all that was announced came. The reply's error does not tell: on a busy machine
    // Qt's client sometimes finishes such a reply without one.
    bool cut() const { return body.size() < announced; }
};

// What the player does: a GET, with a range or without.
Got get(const QUrl &url, const QByteArray &range = { }, const QByteArray &verb = "GET")
{
    QNetworkAccessManager network;
    QNetworkRequest request(url);
    if (!range.isEmpty())
        request.setRawHeader("Range", range);
    QNetworkReply *reply = network.sendCustomRequest(request, verb);
    QSignalSpy finished(reply, &QNetworkReply::finished);
    if (!reply->isFinished() && !finished.wait(20000))
        return { -1 };
    Got got { reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), reply->readAll(),
        reply->rawHeader("Content-Range"), reply->rawHeader("Content-Length").toLongLong() };
    delete reply;
    return got;
}

QByteArray footage(qint64 bytes)
{
    QByteArray data(bytes, Qt::Uninitialized);
    QRandomGenerator generator(7);
    for (qint64 i = 0; i < bytes; ++i)
        data[i] = char(generator.generate() & 0xff);
    return data;
}

// What a raw connection receives until the relay closes it.
QByteArray rawAnswer(const QUrl &url, const QByteArray &request)
{
    QTcpSocket socket;
    socket.connectToHost(u"127.0.0.1"_s, quint16(url.port()));
    if (!socket.waitForConnected(5000))
        return "<no connection>";
    socket.write(request);
    QByteArray answer;
    QDeadlineTimer deadline(10000);
    while (socket.state() != QAbstractSocket::UnconnectedState && !deadline.hasExpired()) {
        socket.waitForReadyRead(100);
        answer += socket.readAll();
    }
    return answer + socket.readAll();
}

} // namespace

class TestStreamRelay : public QObject {
    Q_OBJECT

    QTemporaryDir m_home;

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_home.isValid());
        fake::usePrivateFolders(m_home.path());
    }

    // The heart of it: the player reads the footage, whole and in ranges, as often as it
    // loops; the host is asked once, and no file appears anywhere.
    void footageIsStreamedThroughMemoryOnly()
    {
        const auto before = fake::persistentFiles();
        fake::FakeHttp host;
        const QByteArray data = footage(3 << 20); // more than a socket's backlog
        host.setHandler(fake::rangedFile("/scene.webm", data));
        StreamRelay relay({ host.origin() }, kFast);
        const QUrl local = relay.open(host.url(u"/scene.webm"_s), data.size());
        QVERIFY(local.isValid());
        QCOMPARE(local.host(), u"127.0.0.1"_s);
        QVERIFY(QRegularExpression(u"^/[0-9a-f]{32}\\.webm$"_s).match(local.path()).hasMatch());
        QCOMPARE(relay.streams(), 1);

        Got whole = get(local);
        QCOMPARE(whole.status, 200);
        QCOMPARE(whole.body.size(), data.size());
        QVERIFY(whole.body == data);
        QTRY_COMPARE(relay.filled(local), data.size());
        QCOMPARE(relay.bufferedBytes(), data.size());

        // The loop and the seeks come from memory.
        const Got part = get(local, "bytes=100-199");
        QCOMPARE(part.status, 206);
        QVERIFY(part.body == data.mid(100, 100));
        QCOMPARE(part.contentRange, "bytes 100-199/" + QByteArray::number(data.size()));
        const Got tail = get(local, "bytes=3145000-");
        QCOMPARE(tail.status, 206);
        QVERIFY(tail.body == data.mid(3145000));
        whole = get(local);
        QVERIFY(whole.body == data);
        QCOMPARE(host.requests.size(), 1);
        QCOMPARE(host.requests.first().headers.value("user-agent"), userAgent());

        QCOMPARE(fake::newFiles(before), QStringList());
        relay.close(local);
        QCOMPARE(relay.streams(), 0);
        QCOMPARE(relay.bufferedBytes(), 0);
        QCOMPARE(relay.filled(local), 0);
        QCOMPARE(get(local).status, 404);
        relay.close(local); // twice is harmless
    }

    void theRateIsHonoured()
    {
        fake::FakeHttp host;
        const QByteArray data = footage(200000);
        host.setHandler(fake::rangedFile("/scene.webm", data));
        // 800 kbit/s: 100 kB a second, 5 kB a tick; at most a second's worth saved up.
        StreamRelay relay({ host.origin() }, 800000);
        QElapsedTimer timer;
        timer.start();
        const QUrl local = relay.open(host.url(u"/scene.webm"_s), data.size());
        QTRY_COMPARE_WITH_TIMEOUT(relay.filled(local), data.size(), 10000);
        QVERIFY2(timer.elapsed() >= 900, qPrintable(QString::number(timer.elapsed())));
        QVERIFY(get(local).body == data);
    }

    void wrongRequestsAreRefused()
    {
        fake::FakeHttp host;
        const QByteArray data = footage(1000);
        host.setHandler(fake::rangedFile("/scene.webm", data));
        StreamRelay relay({ host.origin() }, kFast);
        const QUrl local = relay.open(host.url(u"/scene.webm"_s), data.size());
        QCOMPARE(get(local, "bytes=1000-").status, 416);
        QCOMPARE(get(local, "bytes=5-2").status, 416);
        QCOMPARE(get(local, { }, "POST").status, 502);
        QUrl other = local;
        other.setPath(u"/0123.webm"_s);
        QCOMPARE(get(other).status, 404);
        // Headers that never end are cut off; a request in pieces is read whole.
        QCOMPARE(rawAnswer(local, "GET / HTTP/1.1\r\nX: " + QByteArray(9000, 'x')), QByteArray());
        QTcpSocket socket;
        socket.connectToHost(u"127.0.0.1"_s, quint16(local.port()));
        QVERIFY(socket.waitForConnected(5000));
        socket.write("GET " + local.path().toLatin1() + " HTTP/1.1\r\n");
        socket.flush();
        QTest::qWait(50);
        socket.write("Range: bytes=0-9\r\n\r\n");
        QByteArray answer;
        QTRY_VERIFY((answer += socket.readAll()).endsWith(data.left(10)));
        QVERIFY(answer.startsWith("HTTP/1.1 206"));
    }

    void onlyAllowedFootageIsOpened()
    {
        fake::FakeHttp host;
        StreamRelay relay({ host.origin() }, kFast);
        QVERIFY(relay.open(QUrl(u"http://127.0.0.1:9/x.webm"_s), 100).isEmpty());
        QVERIFY(relay.open(host.url(u"/x.webm"_s), 0).isEmpty());
        QCOMPARE(relay.streams(), 0);
    }

    void aFailingHostFailsTheStream_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<qint64>("announced");
        QTest::newRow("not found") << 404 << qint64(1000);
        QTest::newRow("longer") << 200 << qint64(999);
        QTest::newRow("shorter") << 200 << qint64(1001);
    }

    void aFailingHostFailsTheStream()
    {
        QFETCH(int, status);
        QFETCH(qint64, announced);
        fake::FakeHttp host;
        host.route(u"/scene.webm"_s, { status, footage(1000) });
        StreamRelay relay({ host.origin() }, kFast);
        QSignalSpy failed(&relay, &StreamRelay::failed);
        const QUrl local = relay.open(host.url(u"/scene.webm"_s), announced);
        QVERIFY(failed.wait(10000));
        QCOMPARE(failed.first().first().toUrl(), local);
        QCOMPARE(relay.bufferedBytes(), 0);
        QCOMPARE(get(local).status, 502);
        QCOMPARE(failed.size(), 1);
    }

    void aReaderWaitingForTheFillIsCutWhenItFails()
    {
        fake::FakeHttp host;
        host.route(u"/scene.webm"_s, { 200, footage(1000), { }, 300 });
        StreamRelay relay({ host.origin() }, kFast);
        QSignalSpy failed(&relay, &StreamRelay::failed);
        const QUrl local = relay.open(host.url(u"/scene.webm"_s), 2000);
        const Got got = get(local);
        QCOMPARE(failed.size(), 1);
        QCOMPARE(got.status, 200);
        QVERIFY(got.cut());
    }

    void anUnreachableHostFailsTheStream()
    {
        StreamRelay relay({ u"http://127.0.0.1:9"_s }, kFast);
        QSignalSpy failed(&relay, &StreamRelay::failed);
        relay.open(QUrl(u"http://127.0.0.1:9/scene.webm"_s), 1000);
        QVERIFY(failed.wait(10000));
    }

    void redirectsStayWithinTheOrigins()
    {
        fake::FakeHttp host;
        const QByteArray data = footage(1000);
        // The moved file answers late: the relay waits through the redirect.
        host.setHandler([data](const fake::SeenRequest &request) {
            std::optional<fake::Response> response = fake::rangedFile("/moved.webm", data)(request);
            if (response)
                response->delayMs = 300;
            return response;
        });
        host.route(u"/scene.webm"_s, { 302, { }, { { "Location", "/moved.webm" } } });
        host.route(u"/away.webm"_s, { 302, { }, { { "Location", "http://127.0.0.1:9/x.webm" } } });
        StreamRelay relay({ host.origin() }, kFast);
        const QUrl local = relay.open(host.url(u"/scene.webm"_s), data.size());
        QVERIFY(get(local).body == data);
        // Passed on, too.
        const QUrl passed = relay.open(host.url(u"/scene.webm"_s), kMaxRelayBuffer + 1);
        QVERIFY(get(passed, "bytes=10-19").body == data.mid(10, 10));
        QSignalSpy failed(&relay, &StreamRelay::failed);
        relay.open(host.url(u"/away.webm"_s), data.size());
        QVERIFY(failed.wait(10000));
    }

    // A WebM file's index sits at its end: the player reads it before the fill gets there. That
    // range is fetched by itself, and the fill goes on.
    void aReadFarAheadIsFetchedByItself()
    {
        fake::FakeHttp host;
        const QByteArray data = footage(6 << 20);
        host.setHandler(fake::rangedFile("/scene.webm", data));
        // 8 Mbit/s: 1 MB a second, so the fill is far from the end when the index is read.
        StreamRelay relay({ host.origin() }, 8e6);
        const QUrl local = relay.open(host.url(u"/scene.webm"_s), data.size());
        const qint64 from = data.size() - 1000;
        const Got index = get(local, "bytes=" + QByteArray::number(from) + '-');
        QCOMPARE(index.status, 206);
        QVERIFY(index.body == data.mid(from));
        QCOMPARE(host.requests.size(), 2);
        QCOMPARE(
            host.requests.last().headers.value("range"), "bytes=" + QByteArray::number(from) + '-');
        QVERIFY(relay.filled(local) < data.size());
        QTRY_COMPARE_WITH_TIMEOUT(relay.filled(local), data.size(), 30000);
    }

    // Footage too large to keep is passed on, range by range.
    void largeFootageIsPassedOn()
    {
        fake::FakeHttp host;
        const QByteArray data = footage(5000);
        host.setHandler(fake::rangedFile("/scene.webm", data));
        StreamRelay relay({ host.origin() }, kFast);
        const qint64 claimed = kMaxRelayBuffer + 1;
        const QUrl local = relay.open(host.url(u"/scene.webm"_s), claimed);
        QCOMPARE(relay.filled(local), 0);
        const Got part = get(local, "bytes=10-19");
        QCOMPARE(part.status, 206);
        QVERIFY(part.body == data.mid(10, 10));
        const Got start = get(local, "bytes=0-99");
        QVERIFY(start.body == data.left(100));
        QCOMPARE(relay.bufferedBytes(), 0);
        // The host's file ends before what was claimed: the reader is ended early.
        const Got rest = get(local, "bytes=4990-");
        QVERIFY(rest.body == data.mid(4990));
        QVERIFY(rest.cut());
    }

    void aHostIgnoringTheRangeEndsTheReader()
    {
        fake::FakeHttp host;
        const QByteArray data = footage(5000);
        host.route(u"/scene.webm"_s, { 200, data });
        StreamRelay relay({ host.origin() }, kFast);
        const QUrl local = relay.open(host.url(u"/scene.webm"_s), kMaxRelayBuffer + 1);
        const Got part = get(local, "bytes=10-19");
        QVERIFY(part.body.isEmpty());
        QVERIFY(part.cut());
    }

    void closingStopsEverything()
    {
        fake::FakeHttp host;
        const QByteArray data = footage(400000);
        host.setHandler(fake::rangedFile("/scene.webm", data));
        StreamRelay relay({ host.origin() }, 800000); // slow: still filling when closed
        const QUrl kept = relay.open(host.url(u"/scene.webm"_s), data.size());
        const QUrl passed = relay.open(host.url(u"/scene.webm"_s), kMaxRelayBuffer + 1);
        QTcpSocket waiting;
        waiting.connectToHost(u"127.0.0.1"_s, quint16(kept.port()));
        QVERIFY(waiting.waitForConnected(5000));
        waiting.write("GET " + kept.path().toLatin1() + " HTTP/1.1\r\n\r\n");
        QTcpSocket passing;
        passing.connectToHost(u"127.0.0.1"_s, quint16(passed.port()));
        QVERIFY(passing.waitForConnected(5000));
        passing.write("GET " + passed.path().toLatin1() + " HTTP/1.1\r\n\r\n");
        QTRY_VERIFY(waiting.bytesAvailable() > 0 && passing.bytesAvailable() > 0);
        // What follows a request on the same connection is ignored.
        waiting.write("GET / HTTP/1.1\r\n\r\n");
        QTest::qWait(100);
        QCOMPARE(waiting.state(), QAbstractSocket::ConnectedState);
        QCOMPARE(relay.streams(), 2);
        // Past its first chunk, the passed-on reader goes on.
        QTRY_VERIFY(passing.bytesAvailable() > 20000);
        QCOMPARE(passing.state(), QAbstractSocket::ConnectedState);
        relay.closeAll();
        QCOMPARE(relay.streams(), 0);
        QTRY_COMPARE(waiting.state(), QAbstractSocket::UnconnectedState);
        QTRY_COMPARE(passing.state(), QAbstractSocket::UnconnectedState);
    }

    void aPlayerThatLeavesIsForgotten()
    {
        fake::FakeHttp host;
        const QByteArray data = footage(400000);
        host.setHandler(fake::rangedFile("/scene.webm", data));
        StreamRelay relay({ host.origin() }, 800000);
        const QUrl local = relay.open(host.url(u"/scene.webm"_s), kMaxRelayBuffer + 1);
        QTcpSocket stays;
        stays.connectToHost(u"127.0.0.1"_s, quint16(local.port()));
        QVERIFY(stays.waitForConnected(5000));
        stays.write("GET " + local.path().toLatin1() + " HTTP/1.1\r\n\r\n");
        QTRY_VERIFY(stays.bytesAvailable() > 0);
        {
            QTcpSocket socket;
            socket.connectToHost(u"127.0.0.1"_s, quint16(local.port()));
            QVERIFY(socket.waitForConnected(5000));
            socket.write("GET " + local.path().toLatin1() + " HTTP/1.1\r\n\r\n");
            QTRY_VERIFY(socket.bytesAvailable() > 0);
        }
        QTRY_COMPARE(host.requests.size(), 2);
        QTest::qWait(200); // the relay notices and drops it; the other reader goes on
        QCOMPARE(relay.streams(), 1);
        stays.readAll();
        QTRY_VERIFY(stays.bytesAvailable() > 0);
        QCOMPARE(stays.state(), QAbstractSocket::ConnectedState);
        relay.closeAll();
    }

    void noSocketsLeftMeansNoStream()
    {
        fake::FakeHttp host;
        StreamRelay relay({ host.origin() }, kFast);
        rlimit saved { };
        QCOMPARE(getrlimit(RLIMIT_NOFILE, &saved), 0);
        rlimit tight = saved;
        tight.rlim_cur = std::min<rlim_t>(saved.rlim_cur, 512);
        QCOMPARE(setrlimit(RLIMIT_NOFILE, &tight), 0);
        QList<int> extra;
        for (int fd; (fd = dup(0)) >= 0;)
            extra.append(fd);
        // Every descriptor is taken now: no socket can be made.
        const QUrl local = relay.open(host.url(u"/scene.webm"_s), 100);
        for (const int fd : std::as_const(extra))
            close(fd);
        setrlimit(RLIMIT_NOFILE, &saved);
        QVERIFY(local.isEmpty());
        QVERIFY(relay.open(host.url(u"/scene.webm"_s), 100).isValid());
    }
};

QTEST_GUILESS_MAIN(TestStreamRelay)
#include "test_streamrelay.moc"
