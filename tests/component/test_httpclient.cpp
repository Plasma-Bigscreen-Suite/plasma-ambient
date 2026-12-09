#include "fakehttp.h"
#include "httpclient.h"
#include "scenic.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QSslConfiguration>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

// Sends one request and waits for its reply.
HttpReply fetch(HttpClient &client, const HttpRequest &request)
{
    std::optional<HttpReply> result;
    QObject context;
    client.send(request, &context, [&result](const HttpReply &reply) { result = reply; });
    QDeadlineTimer deadline(10000);
    while (!result && !deadline.hasExpired())
        QTest::qWait(10);
    return result.value_or(HttpReply { HttpReply::Kind(-1) });
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<missing>");
}

} // namespace

class TestHttpClient : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void getAndPost()
    {
        fake::FakeHttp server;
        server.route(u"/a"_s, { 200, "hello" });
        HttpClient client;
        const HttpReply get = fetch(client, { server.url(u"/a"_s) });
        QCOMPARE(get.kind, HttpReply::Ok);
        QCOMPARE(get.status, 200);
        QCOMPARE(get.body, QByteArray("hello"));
        QCOMPARE(server.requests.last().method, QByteArray("GET"));

        HttpRequest post { server.url(u"/a"_s), "{\"x\":1}" };
        post.headers.append(qMakePair(QByteArray("x-api-key"), QByteArray("k")));
        QCOMPARE(fetch(client, post).kind, HttpReply::Ok);
        const fake::SeenRequest &seen = server.requests.last();
        QCOMPARE(seen.method, QByteArray("POST"));
        QCOMPARE(seen.body, QByteArray("{\"x\":1}"));
        QCOMPARE(seen.headers.value("content-type"), QByteArray("application/json"));
        QCOMPARE(seen.headers.value("x-api-key"), QByteArray("k"));
        QCOMPARE(client.inFlight(), 0);
    }

    void sendsUserAgent()
    {
        fake::FakeHttp server;
        HttpClient client;
        fetch(client, { server.url(u"/ua"_s) });
        QCOMPARE(server.requests.last().headers.value("user-agent"), userAgent());
    }

    void timesOut()
    {
        fake::FakeHttp server;
        server.route(u"/slow"_s, { 200, "late", { }, 500 });
        HttpClient client;
        HttpRequest request { server.url(u"/slow"_s) };
        request.timeoutMs = 100;
        QCOMPARE(fetch(client, request).kind, HttpReply::Timeout);
    }

    void refusesBodiesOverTheCap()
    {
        fake::FakeHttp server;
        server.route(u"/big"_s, { 200, QByteArray(5000, 'x') });
        HttpClient client;
        HttpRequest request { server.url(u"/big"_s) };
        request.maxBytes = 1000;
        const HttpReply reply = fetch(client, request);
        QCOMPARE(reply.kind, HttpReply::TooLarge);
        QVERIFY(reply.body.isEmpty());
    }

    void savesToFileAtomically()
    {
        QTemporaryDir dir;
        fake::FakeHttp server;
        server.route(u"/f"_s, { 200, "picture" });
        server.route(u"/big"_s, { 200, QByteArray(5000, 'x') });
        server.route(u"/gone"_s, { 404, "nope" });
        HttpClient client;
        const QString target = dir.filePath(u"item"_s);
        HttpRequest request { server.url(u"/f"_s) };
        request.saveTo = target;
        QCOMPARE(fetch(client, request).kind, HttpReply::Ok);
        QCOMPARE(readFile(target), QByteArray("picture"));
        QCOMPARE(
            QFile::permissions(target) & 0x6077, QFileDevice::ReadOwner | QFileDevice::WriteOwner);

        // Failures leave the old file alone and nothing else behind.
        request.url = server.url(u"/big"_s);
        request.maxBytes = 1000;
        QCOMPARE(fetch(client, request).kind, HttpReply::TooLarge);
        request.url = server.url(u"/gone"_s);
        QCOMPARE(fetch(client, request).kind, HttpReply::Http);
        QCOMPARE(readFile(target), QByteArray("picture"));
        QCOMPARE(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden), QStringList { u"item"_s });
    }

    void vanishedDirectoryFailsAtCommit()
    {
        QTemporaryDir dir;
        const QString sub = dir.filePath(u"sub"_s);
        QVERIFY(QDir().mkpath(sub));
        fake::FakeHttp server;
        server.route(u"/f"_s, { 200, "picture", { }, 300 });
        HttpClient client;
        std::optional<HttpReply> result;
        QObject context;
        HttpRequest request { server.url(u"/f"_s) };
        request.saveTo = sub + u"/item"_s;
        client.send(request, &context, [&result](const HttpReply &reply) { result = reply; });
        QVERIFY(QDir(sub).removeRecursively());
        QTRY_VERIFY(result.has_value());
        QCOMPARE(result->kind, HttpReply::Network);
    }

    void logsOnlyRedactedUrls()
    {
        // The test environment turns debug output off; this filter turns it on for ambient.http.
        static QLoggingCategory::CategoryFilter rules = nullptr;
        rules = QLoggingCategory::installFilter(nullptr);
        QLoggingCategory::installFilter([](QLoggingCategory *category) {
            rules(category);
            if (qstrcmp(category->categoryName(), "ambient.http") == 0)
                category->setEnabled(QtDebugMsg, true);
        });
        static QStringList logged;
        logged.clear();
        const auto previous
            = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &,
                                         const QString &message) { logged.append(message); });
        fake::FakeHttp server;
        HttpClient client;
        fetch(client, { server.url(u"/private/path?key=secret"_s) });
        qInstallMessageHandler(previous);
        QLoggingCategory::installFilter(rules);
        QVERIFY(!logged.isEmpty());
        for (const QString &line : std::as_const(logged)) {
            QVERIFY2(!line.contains(u"secret"_s) && !line.contains(u"private"_s), qPrintable(line));
        }
        QVERIFY(logged.first().startsWith(u"GET http://127.0.0.1:"_s));
    }

    void unwritableTargetFails()
    {
        fake::FakeHttp server;
        HttpClient client;
        HttpRequest request { server.url(u"/f"_s) };
        request.saveTo = u"/nonexistent/dir/item"_s;
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"cannot write"_s));
        QCOMPARE(fetch(client, request).kind, HttpReply::Network);
        QVERIFY(server.requests.isEmpty());
    }

    void httpErrorCarriesStatus()
    {
        fake::FakeHttp server;
        server.route(u"/denied"_s, { 403, "{\"message\":\"no\"}" });
        HttpClient client;
        const HttpReply reply = fetch(client, { server.url(u"/denied"_s) });
        QCOMPARE(reply.kind, HttpReply::Http);
        QCOMPARE(reply.status, 403);
    }

    void connectionRefusedIsNetwork()
    {
        QUrl closed;
        {
            fake::FakeHttp server;
            closed = server.url(u"/x"_s);
        }
        HttpClient client;
        QCOMPARE(fetch(client, { closed }).kind, HttpReply::Network);
        fake::FakeHttp dropper;
        dropper.route(u"/drop"_s, { 200, { }, { }, 0, true });
        QCOMPARE(fetch(client, { dropper.url(u"/drop"_s) }).kind, HttpReply::Network);
    }

    void redirectsOnlyToHttps()
    {
        fake::FakeHttp server;
        fake::FakeHttp other;
        other.route(u"/target"_s, { 200, "elsewhere" });
        server.route(u"/moved"_s, { 302, { }, { { "Location", "/here" } } });
        server.route(u"/here"_s, { 200, "same origin" });
        server.route(u"/away"_s,
            { 302, { }, { { "Location", other.url(u"/target"_s).toString().toUtf8() } } });
        server.route(u"/secure"_s, { 302, { }, { { "Location", "https://127.0.0.1:1/x" } } });
        HttpClient client;
        const HttpReply same = fetch(client, { server.url(u"/moved"_s) });
        QCOMPARE(same.kind, HttpReply::Ok);
        QCOMPARE(same.body, QByteArray("same origin"));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"refused a redirect"_s));
        QCOMPARE(fetch(client, { server.url(u"/away"_s) }).kind, HttpReply::Network);
        QVERIFY(other.requests.isEmpty());
        // Followed (and then fails: nothing listens on port 1).
        QCOMPARE(fetch(client, { server.url(u"/secure"_s) }).kind, HttpReply::Network);
    }

    void tlsIsVerified()
    {
        QTemporaryDir dir;
        const auto tls = fake::selfSignedTls(dir.path());
        if (!tls)
            QSKIP("the openssl tool is not installed");
        fake::FakeHttp server(tls);
        server.route(u"/x"_s, { 200, "secret" });
        HttpClient client;
        const HttpReply reply = fetch(client, { server.url(u"/x"_s) });
        QCOMPARE(reply.kind, HttpReply::Network);
        QVERIFY(reply.body.isEmpty());
        QVERIFY(server.requests.isEmpty());
    }

    // The Immich key travels in a header, and QNetworkAccessManager sends every header again
    // to where a redirect points: a request that carries one follows redirects only within its
    // origin, while one without still follows to any https server.
    void headersStayOnTheirServer()
    {
        QTemporaryDir dir;
        const auto tls = fake::selfSignedTls(dir.path());
        if (!tls)
            QSKIP("the openssl tool is not installed");
        const QSslConfiguration before = QSslConfiguration::defaultConfiguration();
        QSslConfiguration trusting = before;
        trusting.addCaCertificate(tls->localCertificate());
        QSslConfiguration::setDefaultConfiguration(trusting);
        const auto restore
            = qScopeGuard([&before] { QSslConfiguration::setDefaultConfiguration(before); });
        fake::FakeHttp server(tls);
        fake::FakeHttp elsewhere(tls);
        elsewhere.route(u"/x"_s, { 200, "elsewhere" });
        QUrl away = elsewhere.url(u"/x"_s);
        away.setHost(u"localhost"_s);
        server.route(u"/away"_s, { 302, { }, { { "Location", away.toString().toUtf8() } } });
        server.route(u"/moved"_s, { 302, { }, { { "Location", "/here" } } });
        server.route(u"/here"_s, { 200, "same server" });
        HttpClient client;

        HttpRequest keyed(server.url(u"/moved"_s));
        keyed.headers.append(qMakePair(QByteArray("x-api-key"), QByteArray("the-key")));
        const HttpReply same = fetch(client, keyed);
        QCOMPARE(same.kind, HttpReply::Ok);
        QCOMPARE(same.body, QByteArray("same server"));
        QCOMPARE(server.requests.last().headers.value("x-api-key"), QByteArray("the-key"));

        keyed.url = server.url(u"/away"_s);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"refused a redirect"_s));
        QCOMPARE(fetch(client, keyed).kind, HttpReply::Network);
        QVERIFY(elsewhere.requests.isEmpty());
        // Another port of the same host is another server too.
        server.route(u"/port"_s,
            { 302, { }, { { "Location", elsewhere.url(u"/x"_s).toString().toUtf8() } } });
        keyed.url = server.url(u"/port"_s);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"refused a redirect"_s));
        QCOMPARE(fetch(client, keyed).kind, HttpReply::Network);
        QVERIFY(elsewhere.requests.isEmpty());

        const HttpReply plain = fetch(client, { server.url(u"/away"_s) });
        QCOMPARE(plain.kind, HttpReply::Ok);
        QCOMPARE(plain.body, QByteArray("elsewhere"));
        QVERIFY(!elsewhere.requests.last().headers.contains("x-api-key"));
    }

    void destroyedContextGetsNoCallback()
    {
        fake::FakeHttp server;
        server.route(u"/slow"_s, { 200, "late", { }, 200 });
        HttpClient client;
        bool called = false;
        {
            QObject context;
            client.send(
                { server.url(u"/slow"_s) }, &context, [&](const HttpReply &) { called = true; });
        }
        QTRY_COMPARE(client.inFlight(), 0);
        QVERIFY(!called);
    }
};

QTEST_GUILESS_MAIN(TestHttpClient)
#include "test_httpclient.moc"
