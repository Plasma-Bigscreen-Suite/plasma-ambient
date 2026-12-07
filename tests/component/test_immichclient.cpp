#include "fakehttp.h"
#include "fakeimmich.h"
#include "httpclient.h"
#include "immichclient.h"
#include "testrandom.h"

#include <QFile>
#include <QImageReader>
#include <QJsonArray>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>

using namespace ambient;
using namespace Qt::StringLiterals;
using fake::FakeAsset;
using fake::FakeImmich;

namespace {

const QString P1 = FakeImmich::uuid(0x101);
const QString P2 = FakeImmich::uuid(0x102);
const QString A1 = FakeImmich::uuid(0x201);
const QString A2 = FakeImmich::uuid(0x202);

QString asset(int n)
{
    return FakeImmich::uuid(n);
}

// 1: P1, A1; 2: P2, A2; 3: P1+P2, A1; 4: nobody; 5-8: P1 and A1 but archived, hidden, trashed,
// locked: never shown.
void fillTable(FakeImmich &server)
{
    server.assets = {
        { asset(1), u"IMAGE"_s, u"timeline"_s, false, false, { A1 }, { P1 } },
        { asset(2), u"IMAGE"_s, u"timeline"_s, false, true, { A2 }, { P2 } },
        { asset(3), u"IMAGE"_s, u"timeline"_s, false, false, { A1 }, { P1, P2 } },
        { asset(4), u"VIDEO"_s, u"timeline"_s, false, false, { }, { } },
        { asset(5), u"IMAGE"_s, u"archive"_s, false, false, { A1 }, { P1 } },
        { asset(6), u"IMAGE"_s, u"hidden"_s, false, false, { A1 }, { P1 } },
        { asset(7), u"IMAGE"_s, u"timeline"_s, true, false, { A1 }, { P1 } },
        { asset(8), u"IMAGE"_s, u"locked"_s, false, false, { A1 }, { P1 } },
    };
}

struct Fixture {
    explicit Fixture(FakeImmich::Shape shape = FakeImmich::Shape::Filter) : server(shape)
    {
        fillTable(server);
        client.setServer(server.base(), server.key);
    }

    // The ids found, sorted; the result in *result.
    QStringList search(const ImmichFilters &filters, ImmichResult *result = nullptr)
    {
        std::optional<ImmichResult> got;
        QList<MediaItem> items;
        client.search(filters, 50, [&](ImmichResult r, const QList<MediaItem> &found) {
            got = r;
            items = found;
        });
        if (!QTest::qWaitFor([&] { return got.has_value(); }, 5000))
            return { u"no answer"_s };
        if (result)
            *result = *got;
        QStringList ids;
        for (const MediaItem &item : std::as_const(items))
            ids.append(item.sourceId);
        std::sort(ids.begin(), ids.end());
        return ids;
    }

    FakeImmich server;
    HttpClient http;
    ImmichClient client { http, ambient::test::seeded(7) };
};

ImmichFilters people(bool all)
{
    ImmichFilters filters;
    filters.people = { P1, P2 };
    filters.allPeople = all;
    filters.media = u"both"_s;
    return filters;
}

} // namespace

class TestImmichClient : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void probeDetectsBothShapes()
    {
        Fixture flat(FakeImmich::Shape::Flat);
        QVERIFY(!flat.client.shape());
        ImmichResult result = ImmichResult::Failed;
        flat.search({ }, &result);
        QCOMPARE(result, ImmichResult::Ok);
        QCOMPARE(*flat.client.shape(), SearchShape::Flat);
        QVERIFY(flat.client.connected());

        Fixture filter(FakeImmich::Shape::Filter);
        filter.search({ }, &result);
        QCOMPARE(result, ImmichResult::Ok);
        QCOMPARE(*filter.client.shape(), SearchShape::Filter);
        // The version is read once.
        filter.search({ });
        QCOMPARE(filter.server.server.count("/api/server/version"), 1);
        // The version itself is asked without the key.
        QVERIFY(!filter.server.server.requests.first().headers.contains("x-api-key"));
    }

    void wrongKeyIsUnauthorized()
    {
        Fixture f;
        f.client.setServer(f.server.base(), u"wrong"_s);
        QSignalSpy connected(&f.client, &ImmichClient::connectedChanged);
        ImmichResult result = ImmichResult::Ok;
        QCOMPARE(f.search({ }, &result), QStringList());
        QCOMPARE(result, ImmichResult::Unauthorized);
        QVERIFY(!f.client.connected());
        QCOMPARE(connected.size(), 0);
        f.client.setServer(f.server.base(), f.server.key);
        f.search({ }, &result);
        QCOMPARE(result, ImmichResult::Ok);
        QCOMPARE(connected.size(), 1);
    }

    void missingPermissionIsForbidden()
    {
        Fixture f;
        f.server.permissions.remove(u"asset.read"_s);
        ImmichResult result = ImmichResult::Ok;
        f.search({ }, &result);
        QCOMPARE(result, ImmichResult::Forbidden);
        QVERIFY(!f.client.connected());
    }

    void anyPeople_filterShape()
    {
        Fixture f(FakeImmich::Shape::Filter);
        QCOMPARE(f.search(people(false)), (QStringList { asset(1), asset(2), asset(3) }));
        QCOMPARE(f.server.searches().size(), 1);
    }

    void allPeople_filterShape()
    {
        Fixture f(FakeImmich::Shape::Filter);
        QCOMPARE(f.search(people(true)), QStringList { asset(3) });
    }

    void anyPeople_flatShape()
    {
        Fixture f(FakeImmich::Shape::Flat);
        QCOMPARE(f.search(people(false)), (QStringList { asset(1), asset(2), asset(3) }));
        // A flat list means ALL: one request per person.
        QCOMPARE(f.server.searches().size(), 2);
    }

    void allPeople_flatShape()
    {
        Fixture f(FakeImmich::Shape::Flat);
        QCOMPARE(f.search(people(true)), QStringList { asset(3) });
        QCOMPARE(f.server.searches().size(), 1);
    }

    void albumsAreAnyInBothShapes()
    {
        ImmichFilters filters;
        filters.albums = { A1, A2 };
        for (const FakeImmich::Shape shape :
            { FakeImmich::Shape::Flat, FakeImmich::Shape::Filter }) {
            Fixture f(shape);
            QCOMPARE(f.search(filters), (QStringList { asset(1), asset(2), asset(3) }));
        }
    }

    void archivedHiddenAndTrashedNeverReturn_bothShapes()
    {
        for (const FakeImmich::Shape shape :
            { FakeImmich::Shape::Flat, FakeImmich::Shape::Filter }) {
            Fixture f(shape);
            ImmichFilters filters;
            filters.media = u"both"_s;
            QCOMPARE(f.search(filters), (QStringList { asset(1), asset(2), asset(3), asset(4) }));
            // Photos only: the video is left out.
            QCOMPARE(f.search(ImmichFilters()), (QStringList { asset(1), asset(2), asset(3) }));
        }
    }

    void neverSendsFilterToAnOldServer()
    {
        Fixture f(FakeImmich::Shape::Flat);
        ImmichFilters filters = people(false);
        filters.albums = { A1 };
        filters.favorites = true;
        filters.takenAfter = u"2024-01-01"_s;
        f.search(filters);
        QVERIFY(!f.server.searches().isEmpty());
        for (const QJsonObject &body : f.server.searches())
            QVERIFY2(!body.contains(u"filter"_s), QJsonDocument(body).toJson().constData());
        // The fake answers a 3.1 server's way: a filter would have returned everything.
        QString bad;
        QCOMPARE(
            f.server
                .evaluate(
                    QJsonObject { { u"filter"_s,
                        QJsonObject { { u"isFavorite"_s, QJsonObject { { u"eq"_s, true } } } } } },
                    &bad)
                .size(),
            6);
    }

    void filterServerRefusesBadBodies()
    {
        // The fake's checks, which the client must never trip.
        FakeImmich server(FakeImmich::Shape::Filter);
        QString bad;
        server.evaluate({ { u"filter"_s, QJsonObject() }, { u"albumIds"_s, QJsonArray() } }, &bad);
        QVERIFY(bad.contains(u"mixed"_s));
        bad.clear();
        server.evaluate({ { u"filter"_s, QJsonObject { { u"nope"_s, 1 } } } }, &bad);
        QVERIFY(bad.contains(u"nope"_s));
        bad.clear();
        server.evaluate(
            { { u"filter"_s,
                QJsonObject { { u"albumIds"_s, QJsonObject { { u"any"_s, QJsonArray() } } } } } },
            &bad);
        QVERIFY(bad.contains(u"at least 1"_s));
        bad.clear();
        server.evaluate({ { u"filter"_s,
                            QJsonObject { { u"albumIds"_s,
                                QJsonObject { { u"any"_s, QJsonArray { u"holiday"_s } } } } } } },
            &bad);
        QVERIFY(bad.contains(u"UUID"_s));
    }

    void idsThatMatchNothingAskNothing()
    {
        Fixture f;
        ImmichFilters filters;
        filters.matchesNothing = true;
        ImmichResult result = ImmichResult::Failed;
        QCOMPARE(f.search(filters, &result), QStringList());
        QCOMPARE(result, ImmichResult::Ok);
        QCOMPARE(f.server.searches().size(), 0);
    }

    void favoritesAndDatesNarrowBothShapes()
    {
        for (const FakeImmich::Shape shape :
            { FakeImmich::Shape::Flat, FakeImmich::Shape::Filter }) {
            Fixture f(shape);
            f.server.assets[0].taken = QDate(2020, 5, 1);
            ImmichFilters filters;
            filters.favorites = true;
            QCOMPARE(f.search(filters), QStringList { asset(2) });
            filters.favorites = false;
            filters.takenAfter = u"2021-01-01"_s;
            filters.takenBefore = u"2024-06-01"_s;
            QCOMPARE(f.search(filters), (QStringList { asset(2), asset(3) }));
            filters.media = u"videos"_s;
            QCOMPARE(f.search(filters), QStringList { asset(4) });
        }
    }

    void albumsAreListed()
    {
        Fixture f;
        f.server.albums = { { A1, u"Holiday"_s }, { A2, u"Garden"_s }, { u"bad"_s, u"Bad"_s } };
        std::optional<ImmichResult> result;
        QList<NamedId> albums;
        f.client.albums([&](ImmichResult r, const QList<NamedId> &found) {
            result = r;
            albums = found;
        });
        QTRY_VERIFY(result.has_value());
        QCOMPARE(*result, ImmichResult::Ok);
        QCOMPARE(albums.size(), 2);
        QCOMPARE(albums[0].name, u"Holiday"_s);
        QCOMPARE(albums[0].count, 6);
        QVERIFY(f.client.connected());
        f.server.permissions.remove(u"album.read"_s);
        result.reset();
        f.client.albums([&](ImmichResult r, const QList<NamedId> &found) {
            result = r;
            albums = found;
        });
        QTRY_VERIFY(result.has_value());
        QCOMPARE(*result, ImmichResult::Forbidden);
        QVERIFY(albums.isEmpty());
    }

    void tagsAreListed()
    {
        Fixture f;
        f.server.tags = { { A2, u"Places/Alps"_s }, { A1, u"Beach"_s } };
        std::optional<ImmichResult> result;
        QList<NamedId> tags;
        const auto collect = [&](ImmichResult r, const QList<NamedId> &found) {
            result = r;
            tags = found;
        };
        f.client.tags(collect);
        QTRY_VERIFY(result.has_value());
        QCOMPARE(*result, ImmichResult::Ok);
        QCOMPARE(tags.size(), 2);
        QCOMPARE(tags[0].name, u"Beach"_s);
        QCOMPARE(tags[1].id, A2);
        f.server.permissions.remove(u"tag.read"_s);
        result.reset();
        f.client.tags(collect);
        QTRY_VERIFY(result.has_value());
        QCOMPARE(*result, ImmichResult::Forbidden);
        QVERIFY(tags.isEmpty());
    }

    void peopleFollowsPages()
    {
        Fixture f;
        f.server.people = { { P1, u"Ann"_s }, { P2, u"Ben"_s }, { asset(0x103), u"Cat"_s },
            { asset(0x104), u"Hidden"_s, true }, { asset(0x105), u"Dan"_s } };
        std::optional<ImmichResult> result;
        QList<NamedId> found;
        f.client.people([&](ImmichResult r, const QList<NamedId> &list) {
            result = r;
            found = list;
        });
        QTRY_VERIFY(result.has_value());
        QCOMPARE(*result, ImmichResult::Ok);
        QStringList names;
        for (const NamedId &person : std::as_const(found))
            names.append(person.name);
        QCOMPARE(names, (QStringList { u"Ann"_s, u"Ben"_s, u"Cat"_s, u"Dan"_s }));
        QCOMPARE(f.server.server.count("/api/people"), 3);
        // A page that fails fails the whole list.
        f.server.permissions.remove(u"person.read"_s);
        result.reset();
        f.client.people([&](ImmichResult r, const QList<NamedId> &list) {
            result = r;
            found = list;
        });
        QTRY_VERIFY(result.has_value());
        QCOMPARE(*result, ImmichResult::Forbidden);
        QVERIFY(found.isEmpty());
        QVERIFY(!f.client.connected());
    }

    void facesAreOptional()
    {
        Fixture f;
        std::optional<QList<QRectF>> faces;
        f.client.faces(asset(1), [&](const QList<QRectF> &boxes) { faces = boxes; });
        QTRY_VERIFY(faces.has_value());
        QCOMPARE(faces->size(), 1);
        QCOMPARE(faces->first(), QRectF(0.25, 0.25, 0.25, 0.5));
        f.server.permissions.remove(u"face.read"_s);
        faces.reset();
        f.client.faces(asset(1), [&](const QList<QRectF> &boxes) { faces = boxes; });
        QTRY_VERIFY(faces.has_value());
        QVERIFY(faces->isEmpty());
        // Not asked again.
        faces.reset();
        f.client.faces(asset(1), [&](const QList<QRectF> &boxes) { faces = boxes; });
        QVERIFY(faces.has_value());
        QCOMPARE(f.server.server.count("/api/faces"), 2);
        // A new server is asked again.
        f.client.setServer(f.server.base(), f.server.key);
        faces.reset();
        f.client.faces(u"not-an-id"_s, [&](const QList<QRectF> &boxes) { faces = boxes; });
        QVERIFY(faces.has_value() && faces->isEmpty());
        f.client.faces(asset(1), [&](const QList<QRectF> &boxes) { faces = boxes; });
        QTRY_COMPARE(f.server.server.count("/api/faces"), 3);
    }

    void mediaCarriesKeyHeader()
    {
        Fixture f;
        QTemporaryDir dir;
        MediaItem image;
        image.sourceId = asset(1);
        std::optional<bool> ok;
        f.client.download(image, dir.filePath(u"image"_s), [&](bool success) { ok = success; });
        QTRY_VERIFY(ok.has_value());
        QVERIFY(*ok);
        QVERIFY(QFile(dir.filePath(u"image"_s)).size() > 0);
        const fake::SeenRequest &request = f.server.server.requests.last();
        QCOMPARE(request.target, "/api/assets/" + asset(1).toUtf8() + "/thumbnail?size=preview");
        QCOMPARE(request.headers.value("x-api-key"), f.server.key.toUtf8());

        MediaItem video;
        video.sourceId = asset(4);
        video.kind = u"video"_s;
        ok.reset();
        f.client.download(video, dir.filePath(u"video"_s), [&](bool success) { ok = success; });
        QTRY_VERIFY(ok.has_value());
        QVERIFY(*ok);
        QCOMPARE(f.server.server.requests.last().target,
            "/api/assets/" + asset(4).toUtf8() + "/video/playback");

        // Unknown assets and ids that are not Immich's fail.
        MediaItem missing;
        missing.sourceId = asset(99);
        ok.reset();
        f.client.download(missing, dir.filePath(u"missing"_s), [&](bool success) { ok = success; });
        QTRY_VERIFY(ok.has_value());
        QVERIFY(!*ok);
        MediaItem bad;
        bad.sourceId = u"../etc"_s;
        ok.reset();
        f.client.download(bad, dir.filePath(u"bad"_s), [&](bool success) { ok = success; });
        QVERIFY(ok.has_value() && !*ok);
    }

    void fullSizeFollowsTheServer()
    {
        Fixture f;
        QTemporaryDir dir;
        FakeAsset big { asset(20) };
        big.size = QSize(6000, 4000);
        FakeAsset heic { asset(21) };
        heic.size = QSize(4032, 3024);
        heic.webSupported = false;
        f.server.assets << big << heic;
        const auto download = [&](const QString &id, bool full) {
            MediaItem item;
            item.sourceId = id;
            std::optional<bool> ok;
            const QString file = dir.filePath(id + (full ? u"-full"_s : u"-preview"_s));
            f.server.server.requests.clear();
            f.client.download(item, file, [&](bool success) { ok = success; }, full);
            if (!QTest::qWaitFor([&] { return ok.has_value(); }, 5000) || !*ok)
                return QSize(-1, -1);
            return QImageReader(file).size();
        };
        const auto targets = [&] {
            QByteArrayList list;
            for (const fake::SeenRequest &request : std::as_const(f.server.server.requests))
                list.append(request.target);
            return list;
        };
        const QByteArray base = "/api/assets/" + asset(20).toUtf8();
        // Full size: a JPEG original, through the server's redirect.
        QCOMPARE(download(asset(20), true), QSize(6000, 4000));
        QCOMPARE(
            targets(), (QByteArrayList { base + "/thumbnail?size=fullsize", base + "/original" }));
        // The preview: 1440 on the long side.
        QCOMPARE(download(asset(20), false), QSize(1440, 960));
        QCOMPARE(targets(), (QByteArrayList { base + "/thumbnail?size=preview" }));
        // An original a browser cannot show, on a server that makes no full-size copies: the
        // server sends its preview.
        QCOMPARE(download(asset(21), true), QSize(1440, 1080));
        // A key that may not download originals: the preview, asked for again.
        f.server.permissions.remove(u"asset.download"_s);
        QCOMPARE(download(asset(20), true), QSize(1440, 960));
        QCOMPARE(targets(),
            (QByteArrayList { base + "/thumbnail?size=fullsize", base + "/original",
                base + "/thumbnail?size=preview" }));
        // No such asset: the preview is tried once, then it fails.
        QCOMPARE(download(asset(99), true), QSize(-1, -1));
        QCOMPARE(targets().size(), 2);
    }

    void keyNeverInLogs()
    {
        static QLoggingCategory::CategoryFilter rules = nullptr;
        rules = QLoggingCategory::installFilter(nullptr);
        QLoggingCategory::installFilter([](QLoggingCategory *category) {
            rules(category);
            if (qstrncmp(category->categoryName(), "ambient", 7) == 0)
                category->setEnabled(QtDebugMsg, true);
        });
        static QStringList logged;
        logged.clear();
        const auto previous
            = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &,
                                         const QString &message) { logged.append(message); });
        {
            Fixture f;
            QTemporaryDir dir;
            f.search(people(false));
            f.client.albums([](ImmichResult, const QList<NamedId> &) { });
            f.client.people([](ImmichResult, const QList<NamedId> &) { });
            f.client.faces(asset(1), [](const QList<QRectF> &) { });
            MediaItem image;
            image.sourceId = asset(1);
            bool done = false;
            f.client.download(image, dir.filePath(u"i"_s), [&](bool) { done = true; });
            QTRY_VERIFY(done);
            f.client.setServer(f.server.base(), u"wrong-key-456"_s);
            f.search({ });
            f.server.serverDown = true;
            f.search({ });
            QTest::qWait(100);
        }
        qInstallMessageHandler(previous);
        QLoggingCategory::installFilter(rules);
        QVERIFY(logged.size() > 5);
        for (const QString &line : std::as_const(logged)) {
            QVERIFY2(!line.contains(u"secret-key-123"_s) && !line.contains(u"wrong-key-456"_s),
                qPrintable(line));
        }
    }

    void timeoutIsUnreachable()
    {
        Fixture f;
        f.client.setTimeoutMs(200);
        f.server.delays.insert(u"/api/server/version"_s, 2000);
        ImmichResult result = ImmichResult::Ok;
        QTest::ignoreMessage(QtWarningMsg, "the server's version cannot be read: unreachable");
        f.search({ }, &result);
        QCOMPARE(result, ImmichResult::Unreachable);
        QVERIFY(!f.client.connected());
        // A slow search too.
        f.server.delays.clear();
        f.server.delays.insert(u"/api/search/random"_s, 2000);
        QTest::ignoreMessage(QtWarningMsg, "search failed: unreachable");
        f.search({ }, &result);
        QCOMPARE(result, ImmichResult::Unreachable);
    }

    void versionChangeIsReDetectedAfterFailure()
    {
        Fixture f(FakeImmich::Shape::Flat);
        f.search({ });
        QCOMPARE(*f.client.shape(), SearchShape::Flat);
        // Upgraded while a search fails.
        f.server.shape = FakeImmich::Shape::Filter;
        f.server.dropped.insert(u"/api/search/random"_s);
        ImmichResult result = ImmichResult::Ok;
        QTest::ignoreMessage(QtWarningMsg, "search failed: unreachable");
        f.search({ }, &result);
        QCOMPARE(result, ImmichResult::Unreachable);
        QVERIFY(!f.client.shape());
        f.server.dropped.clear();
        f.search({ }, &result);
        QCOMPARE(result, ImmichResult::Ok);
        QCOMPARE(*f.client.shape(), SearchShape::Filter);
        QCOMPARE(f.server.server.count("/api/server/version"), 2);
    }

    void answerForAnOldServerIsAFailure()
    {
        Fixture f;
        f.search({ });
        f.server.delays.insert(u"/api/search/random"_s, 500);
        std::optional<ImmichResult> result;
        f.client.search({ }, 10, [&](ImmichResult r, const QList<MediaItem> &) { result = r; });
        QTRY_COMPARE(f.server.searches().size(), 2);
        f.server.delays.clear();
        // The new server answers first; the old answer must not mark it disconnected.
        f.client.setServer(f.server.base(), f.server.key);
        QVERIFY(!f.client.connected());
        ImmichResult fresh = ImmichResult::Failed;
        f.search({ }, &fresh);
        QCOMPARE(fresh, ImmichResult::Ok);
        QVERIFY(f.client.connected());
        QTest::ignoreMessage(QtWarningMsg, "search failed: failed");
        QTRY_VERIFY(result.has_value());
        QCOMPARE(*result, ImmichResult::Failed);
        QVERIFY(f.client.connected());
    }

    void notConfiguredAsksNothing()
    {
        FakeImmich server;
        HttpClient http;
        ImmichClient client(http, ambient::test::seeded(1));
        QVERIFY(!client.configured());
        client.setServer(server.base(), QString());
        QVERIFY(!client.configured());
        std::optional<ImmichResult> searched;
        client.search({ }, 10, [&](ImmichResult r, const QList<MediaItem> &) { searched = r; });
        QVERIFY(searched.has_value());
        QCOMPARE(*searched, ImmichResult::NotConfigured);
        std::optional<ImmichResult> albums;
        client.albums([&](ImmichResult r, const QList<NamedId> &) { albums = r; });
        QVERIFY(albums.has_value());
        QCOMPARE(*albums, ImmichResult::NotConfigured);
        std::optional<ImmichResult> people;
        client.people([&](ImmichResult r, const QList<NamedId> &) { people = r; });
        QVERIFY(people.has_value());
        QCOMPARE(*people, ImmichResult::NotConfigured);
        bool facesDone = false;
        client.faces(FakeImmich::uuid(1), [&](const QList<QRectF> &) { facesDone = true; });
        QVERIFY(facesDone);
        std::optional<bool> downloaded;
        MediaItem item;
        item.sourceId = FakeImmich::uuid(1);
        client.download(item, u"/nonexistent"_s, [&](bool ok) { downloaded = ok; });
        QVERIFY(downloaded.has_value());
        QVERIFY(!*downloaded);
        QVERIFY(server.server.requests.isEmpty());
    }

    void unexpectedAnswersAreFailures()
    {
        // Something that is not Immich at the address.
        fake::FakeHttp other;
        other.route(u"/api/server/version"_s, { 200, "{\"major\":3,\"minor\":4,\"patch\":2}" });
        other.route(u"/api/search/random"_s, { 200, "{}" });
        other.route(u"/api/albums"_s, { 200, "{}" });
        other.route(u"/api/people"_s, { 200, "[]" });
        HttpClient http;
        ImmichClient client(http, ambient::test::seeded(1));
        client.setServer(QUrl(other.origin()), u"k"_s);
        std::optional<ImmichResult> result;
        QTest::ignoreMessage(QtWarningMsg, "search failed: failed");
        client.search({ }, 10, [&](ImmichResult r, const QList<MediaItem> &) { result = r; });
        QTRY_VERIFY(result.has_value());
        QCOMPARE(*result, ImmichResult::Failed);
        result.reset();
        client.albums([&](ImmichResult r, const QList<NamedId> &) { result = r; });
        QTRY_VERIFY(result.has_value());
        QCOMPARE(*result, ImmichResult::Failed);
        result.reset();
        client.people([&](ImmichResult r, const QList<NamedId> &) { result = r; });
        QTRY_VERIFY(result.has_value());
        QCOMPARE(*result, ImmichResult::Failed);

        fake::FakeHttp notImmich;
        notImmich.route(u"/api/server/version"_s, { 200, "{}" });
        client.setServer(QUrl(notImmich.origin()), u"k"_s);
        result.reset();
        QTest::ignoreMessage(QtWarningMsg, "the server's version cannot be read: ok");
        client.search({ }, 10, [&](ImmichResult r, const QList<MediaItem> &) { result = r; });
        QTRY_VERIFY(result.has_value());
        QCOMPARE(*result, ImmichResult::Unreachable);
        // A server error.
        notImmich.route(u"/api/albums"_s, { 500, "{}" });
        result.reset();
        client.albums([&](ImmichResult r, const QList<NamedId> &) { result = r; });
        QTRY_VERIFY(result.has_value());
        QCOMPARE(*result, ImmichResult::Failed);
    }
};

QTEST_GUILESS_MAIN(TestImmichClient)
#include "test_immichclient.moc"
