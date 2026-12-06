#include "immich.h"
#include "settings.h"
#include "testrandom.h"

#include <QFile>
#include <QJsonDocument>
#include <QSet>
#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

const QString A1 = u"a1111111-1111-4111-8111-111111111111"_s;
const QString A2 = u"b2222222-2222-4222-8222-222222222222"_s;
const QString P1 = u"c3333333-3333-4333-8333-333333333333"_s;
const QString P2 = u"d4444444-4444-4444-8444-444444444444"_s;
const QString T1 = u"e5555555-5555-4555-8555-555555555555"_s;

QJsonDocument fixture(const char *name)
{
    QFile file(QStringLiteral(AMBIENT_FIXTURES "/immich/") + QLatin1StringView(name));
    if (!file.open(QIODevice::ReadOnly))
        qFatal("missing fixture %s", name);
    return QJsonDocument::fromJson(file.readAll());
}

QJsonObject filterOf(const ImmichFilters &filters)
{
    const QList<QJsonObject> bodies
        = randomSearchBodies(filters, SearchShape::Filter, 100, test::seeded(1));
    Q_ASSERT(bodies.size() == 1);
    return bodies[0].value("filter"_L1).toObject();
}

const QJsonObject timelineOnly { { u"visibility"_s, QJsonObject { { u"eq"_s, u"timeline"_s } } },
    { u"trashedAt"_s, QJsonObject { { u"eq"_s, QJsonValue::Null } } } };

QJsonObject with(QJsonObject base, const QJsonObject &more)
{
    for (auto it = more.begin(); it != more.end(); ++it)
        base.insert(it.key(), it.value());
    return base;
}

const QStringList flatFields = { u"albumIds"_s, u"personIds"_s, u"tagIds"_s, u"isFavorite"_s,
    u"type"_s, u"takenAfter"_s, u"takenBefore"_s, u"visibility"_s };

} // namespace

class TestImmich : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void parsesServerVersions()
    {
        const auto v31 = parseServerVersion(fixture("version-3.1.json").object());
        QVERIFY(v31.has_value());
        QCOMPARE(v31->major, 3);
        QCOMPARE(v31->minor, 1);
        QCOMPARE(v31->patch, 0);
        QVERIFY(parseServerVersion(fixture("version-4.0-rc.json").object()).has_value());
        QVERIFY(!parseServerVersion({ { u"major"_s, 3 }, { u"minor"_s, 1 } }).has_value());
        QVERIFY(
            !parseServerVersion({ { u"major"_s, u"3"_s }, { u"minor"_s, 1 }, { u"patch"_s, 0 } })
                .has_value());
    }

    void shapeByVersion()
    {
        QCOMPARE(shapeFor({ 3, 1, 9 }), SearchShape::Flat);
        QCOMPARE(shapeFor({ 3, 2, 0 }), SearchShape::Filter);
        QCOMPARE(shapeFor({ 3, 4, 2 }), SearchShape::Filter);
        QCOMPARE(shapeFor({ 4, 0, 0 }), SearchShape::Filter);
        QCOMPARE(shapeFor({ 2, 7, 5 }), SearchShape::Flat);
    }

    void filtersComeFromTheSettings()
    {
        const ConfigureResult configured = configure(Settings(),
            { { u"albums"_s, QJsonArray { A1 } }, { u"people"_s, QJsonArray { P1, P2 } },
                { u"people_match"_s, u"all"_s }, { u"tags"_s, QJsonArray { T1 } },
                { u"favorites"_s, true }, { u"taken_after"_s, u"2020-01-01"_s },
                { u"taken_before"_s, u"2021-12-31"_s }, { u"media"_s, u"both"_s } },
            { u"all"_s });
        QVERIFY(configured.ok);
        const ImmichFilters filters = filtersFrom(configured.settings);
        QCOMPARE(filters.albums, QStringList { A1 });
        QCOMPARE(filters.people, (QStringList { P1, P2 }));
        QVERIFY(filters.allPeople);
        QCOMPARE(filters.tags, QStringList { T1 });
        QVERIFY(filters.favorites);
        QCOMPARE(filters.takenAfter, u"2020-01-01"_s);
        QCOMPARE(filters.takenBefore, u"2021-12-31"_s);
        QCOMPARE(filters.media, u"both"_s);
        QVERIFY(!filtersFrom(Settings()).allPeople);
        QVERIFY(!filters.matchesNothing);
        QVERIFY(!filtersFrom(Settings()).matchesNothing);
    }

    void idsThatAreNotUuidsAreLeftOut_data()
    {
        QTest::addColumn<QString>("key");
        QTest::newRow("albums") << u"albums"_s;
        QTest::newRow("people") << u"people"_s;
        QTest::newRow("tags") << u"tags"_s;
    }

    void idsThatAreNotUuidsAreLeftOut()
    {
        QFETCH(QString, key);
        const ConfigureResult mixed = configure(
            Settings(), { { key, QJsonArray { u"holiday:2024"_s, A1 } } }, { u"all"_s });
        QVERIFY(mixed.ok);
        ImmichFilters filters = filtersFrom(mixed.settings);
        const QStringList kept = key == u"albums"_s ? filters.albums
            : key == u"people"_s                    ? filters.people
                                                    : filters.tags;
        QCOMPARE(kept, QStringList { A1 });
        QVERIFY(!filters.matchesNothing);
        // None left: the list matches nothing instead of everything.
        const ConfigureResult none
            = configure(Settings(), { { key, QJsonArray { u"holiday:2024"_s } } }, { u"all"_s });
        QVERIFY(none.ok);
        filters = filtersFrom(none.settings);
        QVERIFY(filters.matchesNothing);
    }

    void filterBodyAlwaysLimitsToTimelineAndNotTrashed()
    {
        const QList<QJsonObject> bodies
            = randomSearchBodies(ImmichFilters(), SearchShape::Filter, 100, test::seeded(1));
        QCOMPARE(bodies.size(), 1);
        QCOMPARE(bodies[0],
            QJsonObject({ { u"size"_s, 100 }, { u"withExif"_s, true },
                { u"filter"_s,
                    with(timelineOnly,
                        { { u"type"_s, QJsonObject { { u"eq"_s, u"IMAGE"_s } } } }) } }));
    }

    void filterPeopleAny()
    {
        ImmichFilters filters;
        filters.people = { P1, P2 };
        QCOMPARE(filterOf(filters).value("personIds"_L1).toObject(),
            QJsonObject({ { u"any"_s, QJsonArray { P1, P2 } } }));
    }

    void filterPeopleAll()
    {
        ImmichFilters filters;
        filters.people = { P1, P2 };
        filters.allPeople = true;
        filters.albums = { A1, A2 };
        filters.tags = { T1 };
        filters.favorites = true;
        QCOMPARE(filterOf(filters),
            with(timelineOnly,
                { { u"type"_s, QJsonObject { { u"eq"_s, u"IMAGE"_s } } },
                    { u"personIds"_s, QJsonObject { { u"all"_s, QJsonArray { P1, P2 } } } },
                    { u"albumIds"_s, QJsonObject { { u"any"_s, QJsonArray { A1, A2 } } } },
                    { u"tagIds"_s, QJsonObject { { u"any"_s, QJsonArray { T1 } } } },
                    { u"isFavorite"_s, QJsonObject { { u"eq"_s, true } } } }));
    }

    void filterTypeForPhotosVideosBoth()
    {
        ImmichFilters filters;
        filters.media = u"videos"_s;
        QCOMPARE(filterOf(filters).value("type"_L1).toObject(),
            QJsonObject({ { u"eq"_s, u"VIDEO"_s } }));
        filters.media = u"both"_s;
        QCOMPARE(filterOf(filters).value("type"_L1).toObject(),
            QJsonObject({ { u"in"_s, QJsonArray { u"IMAGE"_s, u"VIDEO"_s } } }));
    }

    void filterDatesAreWholeDaysUtc()
    {
        ImmichFilters filters;
        filters.takenAfter = u"2020-03-01"_s;
        QCOMPARE(filterOf(filters).value("takenAt"_L1).toObject(),
            QJsonObject({ { u"gte"_s, u"2020-03-01T00:00:00.000Z"_s } }));
        filters.takenBefore = u"2020-03-31"_s;
        QCOMPARE(filterOf(filters).value("takenAt"_L1).toObject(),
            QJsonObject({ { u"gte"_s, u"2020-03-01T00:00:00.000Z"_s },
                { u"lte"_s, u"2020-03-31T23:59:59.999Z"_s } }));
        filters.takenAfter.clear();
        QCOMPARE(filterOf(filters).value("takenAt"_L1).toObject(),
            QJsonObject({ { u"lte"_s, u"2020-03-31T23:59:59.999Z"_s } }));
    }

    void filterOmitsEmptyLists()
    {
        const QJsonObject filter = filterOf(ImmichFilters());
        for (const char *key : { "albumIds", "personIds", "tagIds", "isFavorite", "takenAt" })
            QVERIFY2(!filter.contains(QLatin1StringView(key)), key);
    }

    void filterNeverCarriesFlatFields()
    {
        ImmichFilters filters;
        filters.people = { P1 };
        filters.albums = { A1 };
        filters.favorites = true;
        filters.takenAfter = u"2020-01-01"_s;
        const QJsonObject body
            = randomSearchBodies(filters, SearchShape::Filter, 10, test::seeded(1)).constFirst();
        for (const QString &field : flatFields)
            QVERIFY2(!body.contains(field), qPrintable(field));
    }

    void flatAnyPeopleIsOneRequestPerPerson()
    {
        ImmichFilters filters;
        filters.people = { P1, P2 };
        const QList<QJsonObject> bodies
            = randomSearchBodies(filters, SearchShape::Flat, 100, test::seeded(1));
        QCOMPARE(bodies.size(), 2);
        QCOMPARE(bodies[0].value("personIds"_L1).toArray(), QJsonArray { P1 });
        QCOMPARE(bodies[1].value("personIds"_L1).toArray(), QJsonArray { P2 });
        QCOMPARE(bodies[0].value("size"_L1).toInt(), 50);
    }

    void flatAllPeopleIsOneRequest()
    {
        ImmichFilters filters;
        filters.people = { P1, P2 };
        filters.allPeople = true;
        filters.media = u"videos"_s;
        filters.favorites = true;
        filters.takenAfter = u"2020-01-01"_s;
        filters.takenBefore = u"2020-12-31"_s;
        const QList<QJsonObject> bodies
            = randomSearchBodies(filters, SearchShape::Flat, 100, test::seeded(1));
        QCOMPARE(bodies.size(), 1);
        QCOMPARE(bodies[0],
            QJsonObject(
                { { u"size"_s, 100 }, { u"withExif"_s, true }, { u"visibility"_s, u"timeline"_s },
                    { u"personIds"_s, QJsonArray { P1, P2 } }, { u"isFavorite"_s, true },
                    { u"type"_s, u"VIDEO"_s }, { u"takenAfter"_s, u"2020-01-01T00:00:00.000Z"_s },
                    { u"takenBefore"_s, u"2020-12-31T23:59:59.999Z"_s } }));
    }

    void flatAlbumsAndTagsMultiply()
    {
        ImmichFilters filters;
        filters.albums = { A1, A2 };
        filters.tags = { T1 };
        filters.people = { P1, P2 };
        filters.media = u"both"_s;
        const QList<QJsonObject> bodies
            = randomSearchBodies(filters, SearchShape::Flat, 100, test::seeded(1));
        QCOMPARE(bodies.size(), 4);
        QSet<QString> combinations;
        for (const QJsonObject &body : bodies) {
            QCOMPARE(body.value("tagIds"_L1).toArray(), QJsonArray { T1 });
            QVERIFY(!body.contains("type"_L1));
            combinations.insert(body.value("albumIds"_L1).toArray()[0].toString() + u'+'
                + body.value("personIds"_L1).toArray()[0].toString());
        }
        QCOMPARE(combinations.size(), 4);
    }

    void flatSamplesAboveEightCombinations()
    {
        ImmichFilters filters;
        for (int i = 0; i < 3; ++i)
            filters.albums.append(QStringLiteral("a111111%1-1111-4111-8111-111111111111").arg(i));
        for (int i = 0; i < 3; ++i)
            filters.people.append(QStringLiteral("c333333%1-3333-4333-8333-333333333333").arg(i));
        // 9 combinations; the sequence repeats 4 to prove a repeated pick is not used twice.
        const QList<QJsonObject> bodies = randomSearchBodies(
            filters, SearchShape::Flat, 80, test::sequence({ 4, 4, 0, 1, 2, 3, 5, 6, 7 }));
        QCOMPARE(bodies.size(), 8);
        QSet<QString> distinct;
        for (const QJsonObject &body : bodies)
            distinct.insert(QString::fromUtf8(QJsonDocument(body).toJson()));
        QCOMPARE(distinct.size(), 8);
        QCOMPARE(bodies[0].value("size"_L1).toInt(), 10);
    }

    void flatCarriesVisibilityTimelineAndNeverFilter()
    {
        const QList<QJsonObject> bodies
            = randomSearchBodies(ImmichFilters(), SearchShape::Flat, 30, test::seeded(1));
        QCOMPARE(bodies.size(), 1);
        QCOMPARE(bodies[0].value("visibility"_L1).toString(), u"timeline"_s);
        QCOMPARE(bodies[0].value("type"_L1).toString(), u"IMAGE"_s);
        QVERIFY(!bodies[0].contains("filter"_L1));
    }

    void sizeIsSplitAndBounded()
    {
        QCOMPARE(randomSearchBodies(ImmichFilters(), SearchShape::Filter, 5000, test::seeded(1))[0]
                     .value("size"_L1)
                     .toInt(),
            1000);
        QCOMPARE(randomSearchBodies(ImmichFilters(), SearchShape::Filter, 0, test::seeded(1))[0]
                     .value("size"_L1)
                     .toInt(),
            1);
        ImmichFilters filters;
        filters.people = { P1, P2 };
        QCOMPARE(randomSearchBodies(filters, SearchShape::Flat, 5, test::seeded(1))[0]
                     .value("size"_L1)
                     .toInt(),
            3);
    }

    void parseSearchReadsABareArray()
    {
        const QList<MediaItem> items = parseSearch(fixture("random.json"), u"both"_s);
        QCOMPARE(items.size(), 3);
        QCOMPARE(items[0].key, u"immich-f6666666-6666-4666-8666-666666666666"_s);
        QCOMPARE(items[0].kind, u"image"_s);
        QCOMPARE(items[0].region, u"Lyon, France"_s);
        QCOMPARE(items[0].title, u"June 2023"_s);
        QCOMPARE(items[0].size, QSize(4032, 3024));
        QCOMPARE(items[1].kind, u"video"_s);
        QCOMPARE(items[1].title, u"Picnic by the river"_s);
        QCOMPARE(items[2].title, QString());
        QCOMPARE(items[2].region, QString());
    }

    void parseSearchReadsTheMetadataShape()
    {
        const QList<MediaItem> items = parseSearch(fixture("metadata.json"), u"both"_s);
        QCOMPARE(items.size(), 2);
        QCOMPARE(items[1].sourceId, u"07777777-7777-4777-8777-777777777777"_s);
    }

    void parseSearchDropsAudioOtherAndBadIdsAndAppliesMedia()
    {
        QCOMPARE(parseSearch(fixture("random.json"), u"photos"_s).size(), 2);
        const QList<MediaItem> videos = parseSearch(fixture("random.json"), u"videos"_s);
        QCOMPARE(videos.size(), 1);
        QCOMPARE(videos[0].kind, u"video"_s);
        QVERIFY(parseSearch(QJsonDocument(QJsonObject { }), u"both"_s).isEmpty());
    }

    void regionLeavesOutRepeatedParts()
    {
        const QJsonArray assets { QJsonObject { { u"id"_s, A1 }, { u"type"_s, u"IMAGE"_s },
            { u"exifInfo"_s,
                QJsonObject { { u"city"_s, u"Monaco"_s }, { u"state"_s, u" "_s },
                    { u"country"_s, u"Monaco"_s } } } } };
        QCOMPARE(parseSearch(QJsonDocument(assets), u"photos"_s)[0].region, u"Monaco"_s);
    }

    void mergeDropsDuplicates()
    {
        const QList<MediaItem> a = parseSearch(fixture("random.json"), u"both"_s);
        const QList<MediaItem> b = parseSearch(fixture("metadata.json"), u"both"_s);
        const QList<MediaItem> merged = mergeAssets({ a, b });
        QCOMPARE(merged.size(), 3);
        QCOMPARE(merged[2].key, a[2].key);
    }

    void parsesAlbums()
    {
        const QList<NamedId> albums = parseAlbums(fixture("albums.json").array());
        QCOMPARE(albums.size(), 2);
        QCOMPARE(albums[0].id, A1);
        QCOMPARE(albums[0].name, u"Summer 2023"_s);
        QCOMPARE(albums[0].count, 120);
    }

    void parseTagsUsesTheFullPathSorted()
    {
        const QList<NamedId> tags = parseTags(fixture("tags.json").array());
        QCOMPARE(tags.size(), 3);
        // A tag without a path falls back to its name; the invalid id is dropped.
        QCOMPARE(tags[0].name, u"Beach"_s);
        QCOMPARE(tags[1].name, u"Places"_s);
        QCOMPARE(tags[2].name, u"Places/Alps"_s);
        QCOMPARE(tags[2].id, u"c3333333-3333-4333-8333-333333333333"_s);
    }

    void parsePeopleSkipsHidden()
    {
        const PeoplePage first = parsePeople(fixture("people-page1.json").object());
        QCOMPARE(first.people.size(), 1);
        QCOMPARE(first.people[0].name, u"Alex"_s);
        QVERIFY(first.hasNextPage);
        const PeoplePage second = parsePeople(fixture("people-page2.json").object());
        QCOMPARE(second.people.size(), 1);
        QVERIFY(!second.hasNextPage);
        QVERIFY(parsePeople({ { u"people"_s, QJsonArray { QJsonObject { { u"id"_s, u"x"_s } } } } })
                .people.isEmpty());
    }

    void parseFacesNormalisesAndDropsEmpty()
    {
        const QList<QRectF> faces = parseFaces(fixture("faces.json").array());
        QCOMPARE(faces.size(), 1);
        QCOMPARE(faces[0], QRectF(0.5, 0.25, 0.1, 0.15));
        QVERIFY(parseFaces(QJsonArray { QJsonObject { { u"imageWidth"_s, 10 } } }).isEmpty());
    }

    void normaliseServerUrl_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("url");
        QTest::newRow("plain") << u" https://photos.example "_s << u"https://photos.example"_s;
        QTest::newRow("slash") << u"http://10.0.0.2:2283/"_s << u"http://10.0.0.2:2283"_s;
        QTest::newRow("api") << u"https://photos.example/api/"_s << u"https://photos.example"_s;
        QTest::newRow("subpath") << u"https://h.example/immich//"_s
                                 << u"https://h.example/immich"_s;
        QTest::newRow("user") << u"https://me:pw@photos.example"_s << QString();
        QTest::newRow("query") << u"https://photos.example/?a=1"_s << QString();
        QTest::newRow("fragment") << u"https://photos.example/#x"_s << QString();
        QTest::newRow("ftp") << u"ftp://photos.example"_s << QString();
        QTest::newRow("no host") << u"https://"_s << QString();
        QTest::newRow("junk") << u"photos"_s << QString();
    }

    void normaliseServerUrl()
    {
        QFETCH(QString, text);
        QFETCH(QString, url);
        QString problem;
        const QUrl normalised = ambient::normaliseServerUrl(text, &problem);
        QCOMPARE(normalised.toString(), url);
        QCOMPARE(problem.isEmpty(), !url.isEmpty());
    }

    void buildsEndpointUrls()
    {
        QCOMPARE(immichUrl(QUrl(u"https://h.example/immich"_s), u"/api/albums"_s).toString(),
            u"https://h.example/immich/api/albums"_s);
        QVERIFY(isImmichId(A1));
        QVERIFY(!isImmichId(u"a1111111"_s));
    }

    void filterHashChangesWithEveryFilterAndServer()
    {
        const QUrl server(u"https://photos.example"_s);
        const ImmichFilters base;
        const QByteArray hash = filterHash(server, base);
        QCOMPARE(hash.size(), 16);
        QCOMPARE(filterHash(server, base), hash);
        QVERIFY(filterHash(QUrl(u"https://other.example"_s), base) != hash);
        QList<ImmichFilters> changed;
        for (int i = 0; i < 8; ++i)
            changed.append(base);
        changed[0].albums = { A1 };
        changed[1].people = { P1 };
        changed[2].allPeople = true;
        changed[3].tags = { T1 };
        changed[4].favorites = true;
        changed[5].takenAfter = u"2020-01-01"_s;
        changed[6].takenBefore = u"2020-01-01"_s;
        changed[7].media = u"both"_s;
        QSet<QByteArray> hashes { hash };
        for (const ImmichFilters &filters : changed)
            hashes.insert(filterHash(server, filters));
        QCOMPARE(hashes.size(), 9);
    }
};

QTEST_GUILESS_MAIN(TestImmich)
#include "test_immich.moc"
