#include "app.h"
#include "fakescenic.h"
#include "httpclient.h"
#include "scenic.h"
#include "scenicclient.h"

#include <QSslCertificate>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

struct Fetched {
    bool done = false;
    bool ok = false;
    QList<MediaItem> items;
};

Fetched fetch(ScenicClient &client, const QString &collection)
{
    Fetched result;
    client.fetch(collection, 6,
        [&result](bool ok, const QList<MediaItem> &items) { result = { true, ok, items }; });
    QDeadlineTimer deadline(10000);
    while (!result.done && !deadline.hasExpired())
        QTest::qWait(10);
    return result;
}

std::optional<bool> download(ScenicClient &client, const MediaItem &item, const QString &file)
{
    std::optional<bool> result;
    client.download(item, file, [&result](bool ok) { result = ok; });
    QDeadlineTimer deadline(10000);
    while (!result && !deadline.hasExpired())
        QTest::qWait(10);
    return result;
}

} // namespace

class TestScenicClient : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void walksCategoryPages()
    {
        fake::FakeScenic fake;
        HttpClient http;
        ScenicClient client(http, fake.endpoints());
        const Fetched first = fetch(client, u"mountains"_s);
        QVERIFY(first.ok);
        QVERIFY(!first.items.isEmpty());
        QVERIFY(first.items.first().url.toString().startsWith(fake.server.origin()));
        const QByteArray firstTarget = fake.server.requests.last().target;
        QVERIFY(!firstTarget.contains("gcmcontinue"));
        // The collection's five categories are asked in turn; the sixth request continues the
        // first category where its page ended.
        for (int i = 0; i < 5; ++i)
            QVERIFY(fetch(client, u"mountains"_s).ok);
        QCOMPARE(fake.server.requests.size(), 6);
        QVERIFY(fake.server.requests.last().target.contains("gcmcontinue=file"));
        QCOMPARE(fake.server.requests.last().headers.value("user-agent"), userAgent());
    }

    void skipsEmptyCategory()
    {
        fake::FakeScenic fake;
        fake.commons = fake::FakeScenic::Commons::Empty;
        HttpClient http;
        ScenicClient client(http, fake.endpoints());
        QTest::ignoreMessage(QtInfoMsg, QRegularExpression(u"skipping commons:"_s));
        for (int i = 0; i < 4; ++i) {
            QTest::ignoreMessage(QtInfoMsg, QRegularExpression(u"skipping commons:"_s));
        }
        for (int i = 0; i < 5; ++i)
            QVERIFY(fetch(client, u"mountains"_s).items.isEmpty());
        // Every category is exhausted now: nothing more is asked.
        const Fetched none = fetch(client, u"mountains"_s);
        QVERIFY(none.ok);
        QVERIFY(none.items.isEmpty());
        QCOMPARE(fake.server.requests.size(), 5);
    }

    void failedRequestIsNotOk()
    {
        fake::FakeScenic fake;
        fake.commons = fake::FakeScenic::Commons::Fail;
        HttpClient http;
        ScenicClient client(http, fake.endpoints());
        QVERIFY(!fetch(client, u"mountains"_s).ok);
    }

    void downloadsCommonsItems()
    {
        QTemporaryDir dir;
        fake::FakeScenic fake;
        HttpClient http;
        ScenicClient client(http, fake.endpoints());
        const Fetched page = fetch(client, u"mountains"_s);
        QCOMPARE(download(client, page.items.first(), dir.filePath(u"a"_s)), true);
        QVERIFY(QFile::exists(dir.filePath(u"a"_s)));
        fake.failDownloads = true;
        QCOMPARE(download(client, page.items.first(), dir.filePath(u"b"_s)), false);
    }

    void resolvesNasaAssetThenDownloads()
    {
        QTemporaryDir dir;
        const auto tls = fake::selfSignedTls(dir.path());
        if (!tls)
            QSKIP("the openssl tool is not installed");
        // The test process trusts its own throwaway certificate; verification stays on.
        QSslConfiguration trust = QSslConfiguration::defaultConfiguration();
        trust.addCaCertificate(tls->localCertificate());
        QSslConfiguration::setDefaultConfiguration(trust);

        fake::FakeScenic fake(tls);
        HttpClient http;
        ScenicClient client(http, fake.endpoints());
        // "space": four Commons categories first, then the NASA queries.
        for (int i = 0; i < 4; ++i)
            fetch(client, u"space"_s);
        const Fetched page = fetch(client, u"space"_s);
        QVERIFY(page.ok);
        QVERIFY(!page.items.isEmpty());
        const MediaItem item = page.items.first();
        QVERIFY(item.url.isEmpty());
        QCOMPARE(download(client, item, dir.filePath(u"nasa"_s)), true);
        QVERIFY(fake.server.requests.at(fake.server.requests.size() - 2)
                .path()
                .startsWith("/nasa/asset/"));
        QVERIFY(fake.server.requests.last().path().endsWith("~large.jpg"));
    }

    void failedAssetLookupFails()
    {
        QTemporaryDir dir;
        fake::FakeHttp server;
        Endpoints endpoints;
        endpoints.nasa = server.url(u"/nasa"_s);
        HttpClient http;
        ScenicClient client(http, endpoints);
        MediaItem item;
        item.key = u"nasa-x"_s;
        item.sourceId = u"x"_s;
        QCOMPARE(download(client, item, dir.filePath(u"x"_s)), false);
    }

    void refusesForeignDownloadHost()
    {
        QTemporaryDir dir;
        fake::FakeScenic fake;
        HttpClient http;
        Endpoints endpoints = fake.endpoints();
        endpoints.downloadOrigins = { u"https://upload.wikimedia.org"_s };
        ScenicClient client(http, endpoints);
        const Fetched page = fetch(client, u"mountains"_s);
        const qsizetype before = fake.server.requests.size();
        QTest::ignoreMessage(
            QtWarningMsg, QRegularExpression(u"not downloading from http://127"_s));
        QCOMPARE(download(client, page.items.first(), dir.filePath(u"a"_s)), false);
        QCOMPARE(fake.server.requests.size(), before);
        QVERIFY(!QFile::exists(dir.filePath(u"a"_s)));
    }

    void endpointsComeFromTheEnvironment()
    {
        QTemporaryDir dir;
        const QByteArray saved = qgetenv("PLASMA_AMBIENT_ENDPOINTS");
        qunsetenv("PLASMA_AMBIENT_ENDPOINTS");
        QCOMPARE(endpointsFromEnvironment().commons, Endpoints().commons);

        QFile good(dir.filePath(u"good.json"_s));
        QVERIFY(good.open(QIODevice::WriteOnly));
        good.write("{\"commons\": \"http://127.0.0.1:1/api\"}");
        good.close();
        qputenv("PLASMA_AMBIENT_ENDPOINTS", good.fileName().toUtf8());
        QTest::ignoreMessage(QtWarningMsg, "using the endpoints of PLASMA_AMBIENT_ENDPOINTS");
        QCOMPARE(endpointsFromEnvironment().commons, QUrl(u"http://127.0.0.1:1/api"_s));

        QFile bad(dir.filePath(u"bad.json"_s));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("{\"wat\": 1}");
        bad.close();
        qputenv("PLASMA_AMBIENT_ENDPOINTS", bad.fileName().toUtf8());
        QTest::ignoreMessage(
            QtWarningMsg, QRegularExpression(u"PLASMA_AMBIENT_ENDPOINTS .*defaults"_s));
        QCOMPARE(endpointsFromEnvironment().commons, Endpoints().commons);

        qputenv("PLASMA_AMBIENT_ENDPOINTS", dir.filePath(u"missing.json"_s).toUtf8());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"cannot be read"_s));
        QCOMPARE(endpointsFromEnvironment().nasa, Endpoints().nasa);
        qputenv("PLASMA_AMBIENT_ENDPOINTS", saved);
    }
};

QTEST_GUILESS_MAIN(TestScenicClient)
#include "test_scenicclient.moc"
