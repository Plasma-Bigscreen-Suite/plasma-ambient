// The Immich API as Ambient uses it: version detection, the two shapes of the search request,
// and the parsers. Checked against the server's DTOs and OpenAPI spec at v3.1.0, v3.4.2 and
// v4.0.0-rc.0 (server/src/dtos/search.dto.ts, open-api/immich-openapi-specs.json).
//
// Up to 3.1 the search takes flat fields only (personIds, albumIds, tagIds, isFavorite, type,
// takenAfter, takenBefore); a list in a flat field matches assets that have ALL of its ids.
// From 3.2 the flat fields are deprecated and a structured `filter` exists, where a list filter is
// {"any": [...]} or {"all": [...]}, a boolean is {"eq": true} and the type is {"eq": ...} or
// {"in": [...]}. The two shapes may not be mixed in one request. A 3.1 server silently drops a
// `filter` it does not know, so the filter shape is never sent below 3.2.0. Both shapes always ask
// for the timeline only (no archive, hidden, locked or trashed assets).
#pragma once

#include "media.h"
#include "random.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>

namespace ambient {

class Settings;

struct ServerVersion {
    int major = 0;
    int minor = 0;
    int patch = 0;
};

std::optional<ServerVersion> parseServerVersion(const QJsonObject &response);

enum class SearchShape { Flat, Filter };
SearchShape shapeFor(const ServerVersion &version);

struct ImmichFilters {
    QStringList albums; // any of them
    QStringList people;
    bool allPeople = false; // people: every one of them (true) or any of them (false)
    QStringList tags; // any of them
    bool favorites = false;
    QString takenAfter; // ISO date, inclusive, or empty
    QString takenBefore; // ISO date, inclusive, or empty
    QString media = QStringLiteral("photos"); // photos, videos, both
    // A list asked for ids of which none is an Immich id: nothing can match, so nothing is asked.
    bool matchesNothing = false;
};

// The settings accept ids of the suite-wide shape; Immich takes UUIDs only (anything else is a
// 400), so other ids are left out. A list left empty that way matches nothing rather than
// everything.
ImmichFilters filtersFrom(const Settings &settings);

// The bodies of POST /api/search/random for one refill of about `size` assets.
//
// Filter shape: one request. Flat shape: a flat list means ALL, so "any of these albums" (and
// tags, and people unless all are wanted) needs one request per id; the requests are the
// combinations of those choices. When there are more than maxRequests combinations, a random
// sample of them is asked this time and another sample next time. The results are merged and
// duplicates dropped (mergeAssets).
QList<QJsonObject> randomSearchBodies(const ImmichFilters &filters, SearchShape shape, int size,
    const Random &random, int maxRequests = 8);

// A server address as entered on the television: http or https, a host, no user, query or
// fragment. Returns the normalised base (no trailing slash) or an empty URL with *problem set.
QUrl normaliseServerUrl(const QString &text, QString *problem);

QUrl immichUrl(const QUrl &base, const QString &path); // path such as "/api/albums"

struct NamedId {
    QString id;
    QString name;
    int count = -1;
};

QList<NamedId> parseAlbums(const QJsonArray &response);
// GET /api/tags: each tag by its full path ("Places/Alps"), sorted by it.
QList<NamedId> parseTags(const QJsonArray &response);

struct PeoplePage {
    QList<NamedId> people;
    bool hasNextPage = false;
};
PeoplePage parsePeople(const QJsonObject &response);

// Assets of a search response. Only images and videos with a valid id are kept; the media
// setting is applied again here because the flat shape cannot ask for "images or videos".
QList<MediaItem> parseSearch(const QJsonDocument &response, const QString &media);

// Identifies a server and a filter set: cached Immich items made under another one are not shown.
QByteArray filterHash(const QUrl &server, const ImmichFilters &filters);

QList<MediaItem> mergeAssets(const QList<QList<MediaItem>> &results);

// Face boxes of GET /api/faces, normalised to 0..1.
QList<QRectF> parseFaces(const QJsonArray &response);

bool isImmichId(const QString &id);

} // namespace ambient
