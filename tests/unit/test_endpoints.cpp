#include "endpoints.h"

#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

class TestEndpoints : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void defaults()
    {
        const Endpoints endpoints;
        QCOMPARE(endpoints.commons.host(), u"commons.wikimedia.org"_s);
        QCOMPARE(endpoints.nasa.scheme(), u"https"_s);
        QCOMPARE(endpoints.downloadOrigins.size(), 3);
    }

    void downloadHostAllowList_data()
    {
        QTest::addColumn<QString>("url");
        QTest::addColumn<bool>("allowed");
        QTest::newRow("upload") << u"https://upload.wikimedia.org/x.jpg"_s << true;
        QTest::newRow("thumb") << u"https://thumb.wikimedia.org/a/b.jpg?x=1"_s << true;
        QTest::newRow("nasa") << u"https://images-assets.nasa.gov/image/a~large.jpg"_s << true;
        QTest::newRow("http") << u"http://upload.wikimedia.org/x.jpg"_s << false;
        QTest::newRow("other host") << u"https://evil.example/"_s << false;
        QTest::newRow("port") << u"https://upload.wikimedia.org:8443/x"_s << false;
        QTest::newRow("user") << u"https://me@upload.wikimedia.org/x"_s << false;
        QTest::newRow("file") << u"file:///etc/passwd"_s << false;
    }

    void downloadHostAllowList()
    {
        QFETCH(QString, url);
        QFETCH(bool, allowed);
        QCOMPARE(downloadAllowed(QUrl(url), Endpoints().downloadOrigins), allowed);
    }

    void endpointsOverrideParsesAndValidates()
    {
        QString problem;
        const auto endpoints = parseEndpoints(
            QByteArray("{\"commons\":\"http://127.0.0.1:4000/w/api.php\",")
                + "\"nasa\":\"http://127.0.0.1:4001\",\"releases\":\"http://127.0.0.1:4002/o/r\","
                + "\"download_origins\":[\"http://127.0.0.1:4003\"]}",
            &problem);
        QVERIFY2(endpoints.has_value(), qPrintable(problem));
        QCOMPARE(endpoints->commons.port(), 4000);
        QCOMPARE(endpoints->releases.path(), u"/o/r"_s);
        QVERIFY(
            downloadAllowed(QUrl(u"http://127.0.0.1:4003/m.jpg"_s), endpoints->downloadOrigins));
        QVERIFY(!downloadAllowed(
            QUrl(u"https://upload.wikimedia.org/x"_s), endpoints->downloadOrigins));
        QVERIFY(parseEndpoints("{}", &problem).has_value());

        for (const char *bad :
            { "[]", "{\"x\":\"https://a\"}", "{\"nasa\":\"ftp://a\"}", "{\"nasa\":\"https://u@a\"}",
                "{\"download_origins\":[\"https://a/path\"]}", "{\"download_origins\":[3]}" }) {
            problem.clear();
            QVERIFY2(!parseEndpoints(bad, &problem).has_value(), bad);
            QVERIFY(!problem.isEmpty());
        }
    }
};

QTEST_GUILESS_MAIN(TestEndpoints)
#include "test_endpoints.moc"
