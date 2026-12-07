#include "endpoints.h"
#include "scenic.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QTest>
#include <QUrlQuery>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

QJsonObject fixture(const char *name)
{
    QFile file(QStringLiteral(AMBIENT_FIXTURES "/") + QLatin1StringView(name));
    if (!file.open(QIODevice::ReadOnly))
        qFatal("missing fixture %s", name);
    return QJsonDocument::fromJson(file.readAll()).object();
}

QJsonObject commonsPage(const QString &mime, int width, int height, const QString &licence,
    const QString &artist, const QString &credit, bool thumb)
{
    QJsonObject info { { u"mime"_s, mime }, { u"width"_s, width }, { u"height"_s, height },
        { u"url"_s, u"https://upload.wikimedia.org/o.jpg"_s },
        { u"extmetadata"_s,
            QJsonObject { { u"LicenseShortName"_s, QJsonObject { { u"value"_s, licence } } },
                { u"Artist"_s, QJsonObject { { u"value"_s, artist } } },
                { u"Credit"_s, QJsonObject { { u"value"_s, credit } } } } } };
    if (thumb) {
        info.insert(u"thumburl"_s, u"https://upload.wikimedia.org/t.jpg"_s);
        info.insert(u"thumbwidth"_s, 3840);
        info.insert(u"thumbheight"_s, 2160);
    }
    return QJsonObject { { u"pageid"_s, 7 }, { u"title"_s, u"File:Test.jpg"_s },
        { u"imageinfo"_s, QJsonArray { info } } };
}

QJsonObject commons(const QJsonArray &pages)
{
    return QJsonObject { { u"query"_s, QJsonObject { { u"pages"_s, pages } } } };
}

QJsonObject nasaItem(const QJsonObject &data)
{
    return QJsonObject { { u"data"_s, QJsonArray { data } } };
}

QJsonObject nasa(const QJsonArray &items, const QJsonArray &links = { })
{
    return QJsonObject { { u"collection"_s,
        QJsonObject { { u"items"_s, items }, { u"links"_s, links } } } };
}

} // namespace

class TestScenic : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void everyCollectionOfTheBriefExists()
    {
        QCOMPARE(collectionIds(),
            (QStringList { u"all"_s, u"mountains"_s, u"cities"_s, u"oceans"_s, u"forests"_s,
                u"space"_s, u"landmarks"_s, u"seasonal"_s }));
        for (const Collection &collection : scenicCollections())
            QVERIFY(!collection.name.isEmpty());
        QVERIFY(findCollection(u"space"_s));
        QVERIFY(!findCollection(u"deserts"_s));
        // "all" is the union, without duplicates, and carries the NASA queries.
        const QStringList all = categoriesFor(u"all"_s, 1);
        QCOMPARE(QSet<QString>(all.cbegin(), all.cend()).size(), all.size());
        QVERIFY(all.contains(u"Featured pictures of mountains"_s));
        QVERIFY(all.contains(u"Featured pictures taken from satellites"_s));
        QCOMPARE(nasaQueriesFor(u"all"_s), nasaQueriesFor(u"space"_s));
        QVERIFY(nasaQueriesFor(u"forests"_s).isEmpty());
        QVERIFY(nasaQueriesFor(u"nope"_s).isEmpty());
        QVERIFY(categoriesFor(u"nope"_s, 1).isEmpty());
        QCOMPARE(categoriesFor(u"forests"_s, 7), findCollection(u"forests"_s)->categories);
    }

    void seasonalFollowsTheMonth_data()
    {
        QTest::addColumn<int>("month");
        QTest::addColumn<QString>("first");
        const char *seasons[] = { "snow", "snow", "flowers", "flowers", "flowers", "beaches",
            "beaches", "beaches", "forests", "forests", "forests", "snow" };
        for (int month = 1; month <= 12; ++month)
            QTest::addRow("%d", month)
                << month << u"Featured pictures of "_s + QLatin1StringView(seasons[month - 1]);
    }

    void seasonalFollowsTheMonth()
    {
        QFETCH(int, month);
        QFETCH(QString, first);
        QCOMPARE(categoriesFor(u"seasonal"_s, month).constFirst(), first);
    }

    void userAgentNamesTheProjectOnly()
    {
        QVERIFY(userAgent().startsWith("plasma-ambient/"));
        QVERIFY(
            userAgent().endsWith("(+https://github.com/Plasma-Bigscreen-Suite/plasma-ambient)"));
    }

    void commonsUrlHasEveryParameter()
    {
        const QUrl api(u"https://commons.wikimedia.org/w/api.php"_s);
        const QUrlQuery query(commonsQueryUrl(api, u"Featured pictures of trees"_s, u"tok|1"_s));
        QCOMPARE(query.queryItemValue(u"generator"_s), u"categorymembers"_s);
        QCOMPARE(query.queryItemValue(u"gcmtitle"_s, QUrl::FullyDecoded),
            u"Category:Featured pictures of trees"_s);
        QCOMPARE(query.queryItemValue(u"gcmtype"_s), u"file"_s);
        QCOMPARE(query.queryItemValue(u"gcmlimit"_s), u"50"_s);
        QCOMPARE(query.queryItemValue(u"gcmcontinue"_s, QUrl::FullyDecoded), u"tok|1"_s);
        QCOMPARE(query.queryItemValue(u"iiurlwidth"_s), u"3840"_s);
        QCOMPARE(
            query.queryItemValue(u"iiprop"_s, QUrl::FullyDecoded), u"url|size|mime|extmetadata"_s);
        QVERIFY(query.queryItemValue(u"iiextmetadatafilter"_s, QUrl::FullyDecoded)
                .contains("LicenseShortName|"_L1));
        QCOMPARE(query.queryItemValue(u"formatversion"_s), u"2"_s);
        QVERIFY(!QUrlQuery(commonsQueryUrl(api, u"X"_s, QString())).hasQueryItem(u"gcmcontinue"_s));
    }

    void parseCommonsFixture()
    {
        const ScenicPage page = parseCommons(fixture("commons/featured-mountains.json"));
        QCOMPARE(page.items.size(), 4);
        QCOMPARE(page.refused, 0);
        const MediaItem &first = page.items[0];
        QCOMPARE(first.key, u"commons-22046362"_s);
        QCOMPARE(first.title, u"tianzishan wulingyuan zhangjiajie 2012"_s);
        QCOMPARE(first.attribution, u"chensiyuan · CC BY-SA 4.0 · Wikimedia Commons"_s);
        QCOMPARE(first.size, QSize(3840, 1918));
        QVERIFY(first.url.toString().startsWith("https://"_L1));
        QCOMPARE(first.sourceUrl.toString(),
            u"https://commons.wikimedia.org/wiki/Special:Redirect/page/22046362"_s);
        QCOMPARE(page.items[2].attribution, u"Myrabella · CC BY-SA 3.0 · Wikimedia Commons"_s);
        QVERIFY(page.next.startsWith("file|"_L1));
        // The original as the larger copy, unless it is too large to download (53 MB).
        QCOMPARE(first.fullSize, QSize(8841, 4415));
        QVERIFY(first.fullUrl.path().startsWith("/wikipedia/commons/7/77/"_L1));
        QVERIFY(!first.fullUrl.path().contains("/thumb/"_L1));
        QVERIFY(page.items[1].fullUrl.isEmpty());
        QVERIFY(page.items[1].fullSize.isEmpty());
    }

    void parseCommonsRefusesLicencesOutsideTheList()
    {
        const ScenicPage page = parseCommons(commons(
            { commonsPage(u"image/jpeg"_s, 4000, 2000, u"FAL"_s, u"Ann"_s, QString(), true) }));
        QVERIFY(page.items.isEmpty());
        QCOMPARE(page.refused, 1);
        QVERIFY(page.next.isEmpty());
    }

    void parseCommonsSkipsPortraitAndSmallAndOtherTypes()
    {
        const ScenicPage page = parseCommons(commons({
            commonsPage(u"image/jpeg"_s, 3000, 4000, u"CC0"_s, u"A"_s, QString(), true),
            commonsPage(u"image/jpeg"_s, 1600, 900, u"CC0"_s, u"A"_s, QString(), true),
            commonsPage(u"image/tiff"_s, 8000, 4000, u"CC0"_s, u"A"_s, QString(), true),
            commonsPage(u"image/png"_s, 4000, 2000, u"CC0"_s, QString(), u"<b>NASA</b>"_s, false),
        }));
        QCOMPARE(page.items.size(), 1);
        QCOMPARE(page.refused, 0);
        // Without a thumbnail the original is used; without an artist the credit.
        QCOMPARE(page.items[0].url.toString(), u"https://upload.wikimedia.org/o.jpg"_s);
        QCOMPARE(page.items[0].size, QSize(4000, 2000));
        QCOMPARE(page.items[0].attribution, u"NASA · CC0 · Wikimedia Commons"_s);
    }

    void nasaSearchFixture()
    {
        const QUrl api(u"https://images-api.nasa.gov"_s);
        const QUrlQuery query(nasaSearchUrl(api, u"earth from space"_s, u"image"_s, 3));
        QCOMPARE(nasaSearchUrl(api, u"x"_s, u"image"_s, 1).path(), u"/search"_s);
        QCOMPARE(query.queryItemValue(u"q"_s, QUrl::FullyDecoded), u"earth from space"_s);
        QCOMPARE(query.queryItemValue(u"media_type"_s), u"image"_s);
        QCOMPARE(query.queryItemValue(u"page"_s), u"3"_s);
        QCOMPARE(query.queryItemValue(u"page_size"_s), u"50"_s);

        const ScenicPage page = parseNasaSearch(fixture("nasa/search-image.json"));
        QCOMPARE(page.items.size(), 3);
        QCOMPARE(page.next, u"2"_s);
        QCOMPARE(page.items[0].sourceId, u"sl4-143-4707"_s);
        QVERIFY(page.items[0].key.startsWith("nasa-"_L1));
        QCOMPARE(page.items[0].key.size(), 29);
        QCOMPARE(page.items[0].attribution, u"NASA/JSC · Public domain in the US"_s);
        QCOMPARE(page.items[2].region, u"Greenbelt, MD"_s);
        QCOMPARE(
            page.items[0].sourceUrl.toString(), u"https://images.nasa.gov/details/sl4-143-4707"_s);
        const ScenicPage video = parseNasaSearch(fixture("nasa/search-video.json"));
        QCOMPARE(video.items.size(), 1);
        QCOMPARE(video.items[0].kind, u"video"_s);
        QCOMPARE(nasaAssetUrl(api, video.items[0].sourceId).path(),
            u"/asset/Earth Views from the International Space Station"_s);
    }

    void nasaCreditPrefersSecondaryCreator()
    {
        const ScenicPage page = parseNasaSearch(nasa(
            {
                nasaItem({ { u"nasa_id"_s, u"a"_s }, { u"media_type"_s, u"image"_s },
                    { u"center"_s, u"JPL"_s }, { u"secondary_creator"_s, u"ESA/Hubble"_s } }),
                nasaItem({ { u"nasa_id"_s, u"b"_s }, { u"media_type"_s, u"image"_s } }),
                nasaItem({ { u"nasa_id"_s, u""_s }, { u"media_type"_s, u"image"_s } }),
                nasaItem({ { u"nasa_id"_s, u"c"_s }, { u"media_type"_s, u"audio"_s } }),
            },
            { QJsonObject { { u"rel"_s, u"prev"_s }, { u"href"_s, u"https://x/?page=1"_s } } }));
        QCOMPARE(page.items.size(), 2);
        QCOMPARE(page.items[0].attribution, u"ESA/Hubble · Public domain in the US"_s);
        QCOMPARE(page.items[1].attribution, u"NASA · Public domain in the US"_s);
        QVERIFY(page.next.isEmpty());
    }

    void nasaRefusesCopyrightMentions()
    {
        const ScenicPage page = parseNasaSearch(nasa({
            nasaItem({ { u"nasa_id"_s, u"a"_s }, { u"media_type"_s, u"image"_s },
                { u"description"_s, u"Image Copyright: J. Doe"_s } }),
            nasaItem({ { u"nasa_id"_s, u"b"_s }, { u"media_type"_s, u"image"_s },
                { u"photographer"_s, u"© Someone"_s } }),
        }));
        QVERIFY(page.items.isEmpty());
        QCOMPARE(page.refused, 2);
    }

    void pickNasaFile_data()
    {
        QTest::addColumn<QString>("fixture");
        QTest::addColumn<QString>("kind");
        QTest::addColumn<QString>("url");
        QTest::newRow("image")
            << u"nasa/asset-image.json"_s << u"image"_s
            << u"https://images-assets.nasa.gov/image/iss045e013851/iss045e013851~large.jpg"_s;
        QTest::newRow("video")
            << u"nasa/asset-video.json"_s << u"video"_s
            << u"https://images-assets.nasa.gov/video/Earth%20Views%20from%20the%20International%20Space%20Station/Earth%20Views%20from%20the%20International%20Space%20Station~medium.mp4"_s;
        QTest::newRow("no video in an image asset")
            << u"nasa/asset-image.json"_s << u"video"_s << QString();
    }

    void pickNasaFile()
    {
        QFETCH(QString, fixture);
        QFETCH(QString, kind);
        QFETCH(QString, url);
        QCOMPARE(ambient::pickNasaFile(::fixture(fixture.toLatin1().constData()), kind)
                     .toString(QUrl::FullyEncoded),
            url);
    }

    void pickNasaFilePrefersTheOriginalWhenAsked()
    {
        QCOMPARE(ambient::pickNasaFile(::fixture("nasa/asset-image.json"), u"image"_s, true)
                     .toString(QUrl::FullyEncoded),
            u"https://images-assets.nasa.gov/image/iss045e013851/iss045e013851~orig.jpg"_s);
        // Videos are what they were.
        QVERIFY(ambient::pickNasaFile(::fixture("nasa/asset-video.json"), u"video"_s, true)
                .toString()
                .endsWith("~medium.mp4"_L1));
    }

    void pickNasaFileKeepsHttps()
    {
        const QJsonObject asset { { u"collection"_s,
            QJsonObject { { u"items"_s,
                QJsonArray { QJsonObject { { u"href"_s, u"https://h/x~orig.jpg"_s } } } } } } };
        QCOMPARE(ambient::pickNasaFile(asset, u"image"_s).toString(), u"https://h/x~orig.jpg"_s);
    }
};

QTEST_GUILESS_MAIN(TestScenic)
#include "test_scenic.moc"
