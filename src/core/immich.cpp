#include "immich.h"

#include "settings.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace ambient {

using namespace Qt::StringLiterals;

std::optional<ServerVersion> parseServerVersion(const QJsonObject &response)
{
    const QJsonValue major = response.value("major"_L1);
    const QJsonValue minor = response.value("minor"_L1);
    const QJsonValue patch = response.value("patch"_L1);
    if (!major.isDouble() || !minor.isDouble() || !patch.isDouble())
        return std::nullopt;
    return ServerVersion { major.toInt(), minor.toInt(), patch.toInt() };
}

SearchShape shapeFor(const ServerVersion &version)
{
    // The structured filter was added in v3.2.0.
    if (version.major > 3 || (version.major == 3 && version.minor >= 2))
        return SearchShape::Filter;
    return SearchShape::Flat;
}

namespace {

QStringList immichIds(const QStringList &ids, bool *matchesNothing)
{
    QStringList kept;
    for (const QString &id : ids) {
        if (isImmichId(id))
            kept.append(id);
    }
    if (!ids.isEmpty() && kept.isEmpty())
        *matchesNothing = true;
    return kept;
}

} // namespace

ImmichFilters filtersFrom(const Settings &settings)
{
    ImmichFilters filters;
    filters.albums = immichIds(settings.albums(), &filters.matchesNothing);
    filters.people = immichIds(settings.people(), &filters.matchesNothing);
    filters.allPeople = settings.peopleMatch() == "all"_L1;
    filters.tags = immichIds(settings.tags(), &filters.matchesNothing);
    filters.favorites = settings.favorites();
    filters.takenAfter = settings.takenAfter();
    filters.takenBefore = settings.takenBefore();
    filters.media = settings.media();
    return filters;
}

namespace {

QJsonArray toArray(const QStringList &ids)
{
    return QJsonArray::fromStringList(ids);
}

QString startOfDay(const QString &date)
{
    return date + u"T00:00:00.000Z"_s;
}

QString endOfDay(const QString &date)
{
    return date + u"T23:59:59.999Z"_s;
}

QJsonObject filterBody(const ImmichFilters &filters)
{
    // Only what the timeline shows: never archived, hidden (the video half of a live photo),
    // locked or trashed assets. The filter shape does not leave the trash out by itself.
    QJsonObject filter;
    filter.insert(u"visibility"_s, QJsonObject { { u"eq"_s, u"timeline"_s } });
    filter.insert(u"trashedAt"_s, QJsonObject { { u"eq"_s, QJsonValue::Null } });
    if (!filters.albums.isEmpty())
        filter.insert(u"albumIds"_s, QJsonObject { { u"any"_s, toArray(filters.albums) } });
    if (!filters.people.isEmpty())
        filter.insert(u"personIds"_s,
            QJsonObject { { filters.allPeople ? u"all"_s : u"any"_s, toArray(filters.people) } });
    if (!filters.tags.isEmpty())
        filter.insert(u"tagIds"_s, QJsonObject { { u"any"_s, toArray(filters.tags) } });
    if (filters.favorites)
        filter.insert(u"isFavorite"_s, QJsonObject { { u"eq"_s, true } });
    if (filters.media == "photos"_L1)
        filter.insert(u"type"_s, QJsonObject { { u"eq"_s, u"IMAGE"_s } });
    else if (filters.media == "videos"_L1)
        filter.insert(u"type"_s, QJsonObject { { u"eq"_s, u"VIDEO"_s } });
    else
        filter.insert(
            u"type"_s, QJsonObject { { u"in"_s, QJsonArray { u"IMAGE"_s, u"VIDEO"_s } } });
    QJsonObject taken;
    if (!filters.takenAfter.isEmpty())
        taken.insert(u"gte"_s, startOfDay(filters.takenAfter));
    if (!filters.takenBefore.isEmpty())
        taken.insert(u"lte"_s, endOfDay(filters.takenBefore));
    if (!taken.isEmpty())
        filter.insert(u"takenAt"_s, taken);
    return filter;
}

// One choice per dimension: the ids that go into one flat request.
QList<QStringList> dimension(const QStringList &ids, bool together)
{
    if (ids.isEmpty())
        return { QStringList() };
    if (together)
        return { ids };
    QList<QStringList> choices;
    for (const QString &id : ids)
        choices.append(QStringList { id });
    return choices;
}

QJsonObject flatBody(const ImmichFilters &filters, const QStringList &albums,
    const QStringList &tags, const QStringList &people)
{
    QJsonObject body;
    body.insert(u"visibility"_s, u"timeline"_s); // the flat default also returns archived ones
    if (!albums.isEmpty())
        body.insert(u"albumIds"_s, toArray(albums));
    if (!tags.isEmpty())
        body.insert(u"tagIds"_s, toArray(tags));
    if (!people.isEmpty())
        body.insert(u"personIds"_s, toArray(people));
    if (filters.favorites)
        body.insert(u"isFavorite"_s, true);
    if (filters.media == "photos"_L1)
        body.insert(u"type"_s, u"IMAGE"_s);
    else if (filters.media == "videos"_L1)
        body.insert(u"type"_s, u"VIDEO"_s);
    if (!filters.takenAfter.isEmpty())
        body.insert(u"takenAfter"_s, startOfDay(filters.takenAfter));
    if (!filters.takenBefore.isEmpty())
        body.insert(u"takenBefore"_s, endOfDay(filters.takenBefore));
    return body;
}

} // namespace

QList<QJsonObject> randomSearchBodies(const ImmichFilters &filters, SearchShape shape, int size,
    const Random &random, int maxRequests)
{
    QList<QJsonObject> bodies;
    if (shape == SearchShape::Filter) {
        bodies.append(QJsonObject { { u"filter"_s, filterBody(filters) } });
    } else {
        const QList<QStringList> albums = dimension(filters.albums, false);
        const QList<QStringList> tags = dimension(filters.tags, false);
        const QList<QStringList> people = dimension(filters.people, filters.allPeople);
        const qsizetype total = albums.size() * tags.size() * people.size();
        QList<qsizetype> picked;
        if (total <= maxRequests) {
            for (qsizetype i = 0; i < total; ++i)
                picked.append(i);
        } else {
            QSet<qsizetype> seen;
            while (picked.size() < maxRequests) {
                const qsizetype index = random(static_cast<quint32>(total));
                if (!seen.contains(index)) {
                    seen.insert(index);
                    picked.append(index);
                }
            }
        }
        for (const qsizetype index : std::as_const(picked)) {
            const qsizetype a = index % albums.size();
            const qsizetype t = (index / albums.size()) % tags.size();
            const qsizetype p = index / (albums.size() * tags.size());
            bodies.append(flatBody(filters, albums[a], tags[t], people[p]));
        }
    }
    const int each = qBound(
        1, (size + static_cast<int>(bodies.size()) - 1) / static_cast<int>(bodies.size()), 1000);
    for (QJsonObject &body : bodies) {
        body.insert(u"size"_s, each);
        body.insert(u"withExif"_s, true);
    }
    return bodies;
}

QUrl normaliseServerUrl(const QString &text, QString *problem)
{
    QUrl url(text.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || (url.scheme() != "http"_L1 && url.scheme() != "https"_L1)
        || url.host().isEmpty()) {
        *problem = u"the address must start with http:// or https:// and name a server"_s;
        return { };
    }
    if (!url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment()) {
        *problem = u"the address may not hold a user name, a query or a fragment"_s;
        return { };
    }
    QString path = url.path();
    while (path.endsWith(u'/'))
        path.chop(1);
    if (path.endsWith("/api"_L1))
        path.chop(4);
    url.setPath(path);
    return url;
}

QUrl immichUrl(const QUrl &base, const QString &path)
{
    QUrl url = base;
    url.setPath(base.path() + path);
    return url;
}

bool isImmichId(const QString &id)
{
    static const QRegularExpression uuid(
        u"^[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}$"_s);
    return uuid.match(id).hasMatch();
}

QList<NamedId> parseAlbums(const QJsonArray &response)
{
    QList<NamedId> albums;
    for (const QJsonValue &value : response) {
        const QJsonObject album = value.toObject();
        const QString id = album.value("id"_L1).toString();
        if (!isImmichId(id))
            continue;
        albums.append({ id, album.value("albumName"_L1).toString().left(100),
            album.value("assetCount"_L1).toInt(-1) });
    }
    return albums;
}

QList<NamedId> parseTags(const QJsonArray &response)
{
    QList<NamedId> tags;
    for (const QJsonValue &value : response) {
        const QJsonObject tag = value.toObject();
        const QString id = tag.value("id"_L1).toString();
        if (!isImmichId(id))
            continue;
        const QString path = tag.value("value"_L1).toString();
        tags.append(
            { id, (path.isEmpty() ? tag.value("name"_L1).toString() : path).left(100), -1 });
    }
    std::sort(tags.begin(), tags.end(),
        [](const NamedId &a, const NamedId &b) { return a.name.localeAwareCompare(b.name) < 0; });
    return tags;
}

PeoplePage parsePeople(const QJsonObject &response)
{
    PeoplePage page;
    for (const QJsonValue &value : response.value("people"_L1).toArray()) {
        const QJsonObject person = value.toObject();
        const QString id = person.value("id"_L1).toString();
        if (!isImmichId(id) || person.value("isHidden"_L1).toBool())
            continue;
        page.people.append({ id, person.value("name"_L1).toString().left(100), -1 });
    }
    page.hasNextPage = response.value("hasNextPage"_L1).toBool();
    return page;
}

QList<MediaItem> parseSearch(const QJsonDocument &response, const QString &media)
{
    QList<MediaItem> items;
    // POST /api/search/random answers a bare array; /api/search/metadata {"assets": {"items"}}.
    const QJsonArray assets = response.isArray()
        ? response.array()
        : response.object().value("assets"_L1).toObject().value("items"_L1).toArray();
    for (const QJsonValue &value : assets) {
        const QJsonObject asset = value.toObject();
        const QString id = asset.value("id"_L1).toString();
        const QString type = asset.value("type"_L1).toString();
        const bool image = type == "IMAGE"_L1;
        const bool video = type == "VIDEO"_L1;
        if (!isImmichId(id) || (!image && !video))
            continue;
        if ((image && media == "videos"_L1) || (video && media == "photos"_L1))
            continue;
        MediaItem item;
        item.key = u"immich-"_s + id.toLower();
        item.sourceId = id;
        item.kind = image ? u"image"_s : u"video"_s;
        const QJsonObject exif = asset.value("exifInfo"_L1).toObject();
        QStringList place;
        for (const char *field : { "city", "state", "country" }) {
            const QString part = exif.value(QLatin1StringView(field)).toString().trimmed();
            if (!part.isEmpty() && !place.contains(part))
                place.append(part);
        }
        item.region = place.join(u", "_s).left(80);
        const QString description = exif.value("description"_L1).toString().simplified();
        const QDateTime taken
            = QDateTime::fromString(asset.value("localDateTime"_L1).toString(), Qt::ISODateWithMs);
        item.title = !description.isEmpty()
            ? description.left(100)
            : (taken.isValid() ? QLocale::c().toString(taken.date(), u"MMMM yyyy"_s) : QString());
        item.size = QSize(asset.value("width"_L1).toInt(), asset.value("height"_L1).toInt());
        items.append(item);
    }
    return items;
}

QList<MediaItem> mergeAssets(const QList<QList<MediaItem>> &results)
{
    QList<MediaItem> merged;
    QSet<QString> seen;
    for (const QList<MediaItem> &result : results) {
        for (const MediaItem &item : result) {
            if (!seen.contains(item.key)) {
                seen.insert(item.key);
                merged.append(item);
            }
        }
    }
    return merged;
}

QList<QRectF> parseFaces(const QJsonArray &response)
{
    QList<QRectF> faces;
    for (const QJsonValue &value : response) {
        const QJsonObject face = value.toObject();
        const double width = face.value("imageWidth"_L1).toDouble();
        const double height = face.value("imageHeight"_L1).toDouble();
        const double x1 = face.value("boundingBoxX1"_L1).toDouble();
        const double y1 = face.value("boundingBoxY1"_L1).toDouble();
        const double x2 = face.value("boundingBoxX2"_L1).toDouble();
        const double y2 = face.value("boundingBoxY2"_L1).toDouble();
        if (width <= 0 || height <= 0 || x2 <= x1 || y2 <= y1)
            continue;
        faces.append(QRectF(x1 / width, y1 / height, (x2 - x1) / width, (y2 - y1) / height));
    }
    return faces;
}

QByteArray filterHash(const QUrl &server, const ImmichFilters &filters)
{
    QJsonObject identity;
    identity.insert(u"server"_s, server.toString());
    identity.insert(u"albums"_s, toArray(filters.albums));
    identity.insert(u"people"_s, toArray(filters.people));
    identity.insert(u"all_people"_s, filters.allPeople);
    identity.insert(u"tags"_s, toArray(filters.tags));
    identity.insert(u"favorites"_s, filters.favorites);
    identity.insert(u"taken_after"_s, filters.takenAfter);
    identity.insert(u"taken_before"_s, filters.takenBefore);
    identity.insert(u"media"_s, filters.media);
    const QByteArray text = QJsonDocument(identity).toJson(QJsonDocument::Compact);
    return QCryptographicHash::hash(text, QCryptographicHash::Sha256).toHex().left(16);
}

} // namespace ambient
