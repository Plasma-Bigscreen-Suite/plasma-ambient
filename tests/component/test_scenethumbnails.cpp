#include "fakehttp.h"
#include "httpclient.h"
#include "rangedfile.h"
#include "scenethumbnails.h"

#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

QByteArray jpeg(int width, int height)
{
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(Qt::darkCyan);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPG");
    return data;
}

Catalogue catalogueOf(const fake::FakeHttp &host, const QStringList &ids)
{
    QJsonArray scenes;
    for (const QString &id : ids) {
        scenes.append(QJsonObject { { u"id"_s, id }, { u"title"_s, id }, { u"place"_s, u"P"_s },
            { u"kind"_s, u"stream"_s }, { u"creator"_s, u"C"_s }, { u"licence"_s, u"CC0"_s },
            { u"licence_url"_s, u"https://creativecommons.org/publicdomain/zero/1.0/"_s },
            { u"source_url"_s, u"https://commons.wikimedia.org/wiki/File:X.webm"_s },
            { u"thumbnail"_s, host.url(u"/thumb/"_s + id + u".jpg"_s).toString() },
            { u"duration"_s, 10.0 }, { u"fps"_s, 25.0 },
            { u"renditions"_s,
                QJsonArray { QJsonObject { { u"url"_s, host.url(u"/x.webm"_s).toString() },
                    { u"codec"_s, u"vp9"_s }, { u"width"_s, 854 }, { u"height"_s, 480 },
                    { u"bytes"_s, 1000 } } } } });
    }
    QString problem;
    return *parseCatalogue(
        QJsonDocument(QJsonObject { { u"format"_s, 1 }, { u"verified"_s, u"2026-12-09"_s },
                          { u"scenes"_s, scenes } })
            .toJson(),
        { host.origin() }, &problem);
}

} // namespace

class TestSceneThumbnails : public QObject {
    Q_OBJECT

    QTemporaryDir m_home;

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_home.isValid());
        fake::usePrivateFolders(m_home.path());
    }

    // One after the other, in memory only; a failed one does not stop the rest and is asked
    // again the next time the browser opens.
    void thumbnailsAreFetchedIntoMemory()
    {
        const auto before = fake::persistentFiles();
        fake::FakeHttp host;
        host.route(u"/thumb/a.jpg"_s, { 200, jpeg(500, 281) });
        host.route(u"/thumb/b.jpg"_s, { 404, "gone" });
        host.route(u"/thumb/c.jpg"_s, { 200, "not a picture" });
        host.route(u"/thumb/d.jpg"_s, { 200, jpeg(320, 180) });
        const Catalogue catalogue = catalogueOf(host, { u"a"_s, u"b"_s, u"c"_s, u"d"_s });
        HttpClient http;
        SceneThumbnails thumbnails(http, catalogue);
        QSignalSpy ready(&thumbnails, &SceneThumbnails::ready);
        thumbnails.fetch();
        QVERIFY(thumbnails.busy());
        thumbnails.fetch(); // already busy
        QTRY_VERIFY(!thumbnails.busy() && host.requests.size() == 4);
        QCOMPARE(ready.size(), 2);
        QCOMPARE(ready.at(0).first().toString(), u"a"_s);
        QCOMPARE(ready.at(1).first().toString(), u"d"_s);
        QVERIFY(thumbnails.has(u"a"_s));
        QVERIFY(!thumbnails.has(u"b"_s));
        QCOMPARE(thumbnails.image(u"a"_s).size(), QSize(500, 281));
        QCOMPARE(thumbnails.bytes(), 500 * 281 * 4 + 320 * 180 * 4);
        QCOMPARE(fake::newFiles(before), QStringList());

        // The next opening asks only for the missing ones.
        host.route(u"/thumb/b.jpg"_s, { 200, jpeg(16, 9) });
        thumbnails.fetch();
        QTRY_VERIFY(!thumbnails.busy() && host.requests.size() == 6);
        QVERIFY(thumbnails.has(u"b"_s));
        QCOMPARE(host.count("/thumb/a.jpg"), 1);
    }

    void theProviderServesThemOrATile()
    {
        fake::FakeHttp host;
        host.route(u"/thumb/a.jpg"_s, { 200, jpeg(64, 36) });
        const Catalogue catalogue = catalogueOf(host, { u"a"_s });
        HttpClient http;
        SceneThumbnails thumbnails(http, catalogue);
        std::unique_ptr<QQuickImageProvider> provider(thumbnails.provider());
        QSize size;
        QCOMPARE(provider->requestImage(u"a?0"_s, &size, { }).size(), QSize(16, 9));
        thumbnails.fetch();
        QTRY_VERIFY(thumbnails.has(u"a"_s));
        QCOMPARE(provider->requestImage(u"a?1"_s, &size, { }).size(), QSize(64, 36));
        QCOMPARE(size, QSize(64, 36));
    }
};

QTEST_MAIN(TestSceneThumbnails)
#include "test_scenethumbnails.moc"
