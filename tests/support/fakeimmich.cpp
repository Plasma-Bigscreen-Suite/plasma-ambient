#include "fakeimmich.h"

#include "sizedpicture.h"

#include <QBuffer>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUrlQuery>

namespace fake {

namespace {

using namespace Qt::StringLiterals;

Response json(const QJsonValue &value, int status = 200)
{
    Response response;
    response.status = status;
    response.headers = { { "Content-Type", "application/json" } };
    response.body = value.isArray()
        ? QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact)
        : QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact);
    return response;
}

Response error(int status, const QString &message)
{
    return json(QJsonObject { { u"message"_s, message }, { u"statusCode"_s, status } }, status);
}

QByteArray picture()
{
    QImage image(64, 36, QImage::Format_RGB32);
    image.fill(Qt::darkGreen);
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return buffer.data();
}

bool isUuid(const QString &id)
{
    static const QRegularExpression uuid(
        u"^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$"_s,
        QRegularExpression::CaseInsensitiveOption);
    return uuid.match(id).hasMatch();
}

QStringList strings(const QJsonValue &value)
{
    QStringList list;
    for (const QJsonValue &item : value.toArray())
        list.append(item.toString());
    return list;
}

bool hasAll(const QStringList &have, const QStringList &wanted)
{
    for (const QString &id : wanted) {
        if (!have.contains(id))
            return false;
    }
    return true;
}

bool hasAny(const QStringList &have, const QStringList &wanted)
{
    for (const QString &id : wanted) {
        if (have.contains(id))
            return true;
    }
    return false;
}

QDate dayOf(const QJsonValue &value)
{
    return QDate::fromString(value.toString().left(10), Qt::ISODate);
}

const QStringList kFlatFields { u"albumIds"_s, u"personIds"_s, u"tagIds"_s, u"isFavorite"_s,
    u"type"_s, u"takenAfter"_s, u"takenBefore"_s, u"visibility"_s };
const QStringList kFilterKeys { u"visibility"_s, u"trashedAt"_s, u"albumIds"_s, u"personIds"_s,
    u"tagIds"_s, u"isFavorite"_s, u"type"_s, u"takenAt"_s };

} // namespace

FakeImmich::FakeImmich(Shape serverShape) : shape(serverShape)
{
    server.setHandler([this](const SeenRequest &request) { return answer(request); });
}

QString FakeImmich::uuid(int n)
{
    return u"%1-0000-4000-8000-000000000000"_s.arg(n, 8, 16, QChar(u'0'));
}

QList<QJsonObject> FakeImmich::searches() const
{
    QList<QJsonObject> bodies;
    for (const SeenRequest &request : server.requests) {
        if (request.path() == "/api/search/random")
            bodies.append(QJsonDocument::fromJson(request.body).object());
    }
    return bodies;
}

QStringList FakeImmich::evaluate(const QJsonObject &body, QString *badRequest) const
{
    const bool hasFilter = body.contains(u"filter"_s) && shape == Shape::Filter;
    bool hasFlat = false;
    for (const QString &field : kFlatFields)
        hasFlat = hasFlat || body.contains(field);
    if (hasFilter && hasFlat) {
        *badRequest = u"flat and filter fields cannot be mixed"_s;
        return { };
    }
    const QJsonObject filter = hasFilter ? body.value(u"filter"_s).toObject() : QJsonObject();
    for (auto it = filter.begin(); it != filter.end(); ++it) {
        if (!kFilterKeys.contains(it.key())) {
            *badRequest = u"property filter.%1 should not exist"_s.arg(it.key());
            return { };
        }
    }
    for (const QString &list : { u"albumIds"_s, u"personIds"_s, u"tagIds"_s }) {
        const QJsonObject ids = filter.value(list).toObject();
        for (auto it = ids.begin(); it != ids.end(); ++it) {
            const QStringList values = strings(it.value());
            if (values.isEmpty()) {
                *badRequest
                    = u"filter.%1.%2 must contain at least 1 elements"_s.arg(list, it.key());
                return { };
            }
            for (const QString &id : values) {
                if (!isUuid(id)) {
                    *badRequest
                        = u"each value in filter.%1.%2 must be a UUID"_s.arg(list, it.key());
                    return { };
                }
            }
        }
    }

    QStringList matched;
    for (const FakeAsset &asset : assets) {
        if (asset.visibility == u"locked"_s)
            continue;
        bool keep = true;
        if (hasFilter) {
            const auto list = [&](const QString &name, const QStringList &have) {
                const QJsonObject ids = filter.value(name).toObject();
                if (ids.contains(u"any"_s) && !hasAny(have, strings(ids.value(u"any"_s))))
                    return false;
                if (ids.contains(u"all"_s) && !hasAll(have, strings(ids.value(u"all"_s))))
                    return false;
                if (ids.contains(u"none"_s) && hasAny(have, strings(ids.value(u"none"_s))))
                    return false;
                return true;
            };
            keep = list(u"albumIds"_s, asset.albums) && list(u"personIds"_s, asset.people)
                && list(u"tagIds"_s, asset.tags);
            if (filter.contains(u"visibility"_s))
                keep = keep
                    && asset.visibility
                        == filter.value(u"visibility"_s).toObject().value(u"eq"_s).toString();
            // The filter builder leaves the trash in unless asked.
            if (filter.contains(u"trashedAt"_s))
                keep = keep && !asset.trashed;
            if (filter.contains(u"isFavorite"_s))
                keep = keep
                    && asset.favorite
                        == filter.value(u"isFavorite"_s).toObject().value(u"eq"_s).toBool();
            const QJsonObject type = filter.value(u"type"_s).toObject();
            if (type.contains(u"eq"_s))
                keep = keep && asset.type == type.value(u"eq"_s).toString();
            if (type.contains(u"in"_s))
                keep = keep && strings(type.value(u"in"_s)).contains(asset.type);
            const QJsonObject taken = filter.value(u"takenAt"_s).toObject();
            if (taken.contains(u"gte"_s))
                keep = keep && asset.taken >= dayOf(taken.value(u"gte"_s));
            if (taken.contains(u"lte"_s))
                keep = keep && asset.taken <= dayOf(taken.value(u"lte"_s));
        } else {
            // Flat: lists mean ALL; the default visibility includes archive and hidden; the flat
            // builder leaves the trash out.
            keep = !asset.trashed && hasAll(asset.albums, strings(body.value(u"albumIds"_s)))
                && hasAll(asset.people, strings(body.value(u"personIds"_s)))
                && hasAll(asset.tags, strings(body.value(u"tagIds"_s)));
            if (body.contains(u"visibility"_s))
                keep = keep && asset.visibility == body.value(u"visibility"_s).toString();
            if (body.contains(u"isFavorite"_s))
                keep = keep && asset.favorite == body.value(u"isFavorite"_s).toBool();
            if (body.contains(u"type"_s))
                keep = keep && asset.type == body.value(u"type"_s).toString();
            if (body.contains(u"takenAfter"_s))
                keep = keep && asset.taken >= dayOf(body.value(u"takenAfter"_s));
            if (body.contains(u"takenBefore"_s))
                keep = keep && asset.taken <= dayOf(body.value(u"takenBefore"_s));
        }
        if (keep)
            matched.append(asset.id);
    }
    return matched;
}

Response FakeImmich::search(const QJsonObject &body) const
{
    QString bad;
    const QStringList ids = evaluate(body, &bad);
    if (!bad.isEmpty())
        return error(400, bad);
    const int size = body.value(u"size"_s).toInt(250);
    QJsonArray result;
    for (const FakeAsset &asset : assets) {
        if (!ids.contains(asset.id) || result.size() >= size)
            continue;
        QJsonObject exif { { u"city"_s, asset.city }, { u"description"_s, asset.description } };
        const QSize size = asset.size.isEmpty() ? QSize(64, 36) : asset.size;
        result.append(QJsonObject { { u"id"_s, asset.id }, { u"type"_s, asset.type },
            { u"width"_s, size.width() }, { u"height"_s, size.height() },
            { u"localDateTime"_s, asset.taken.startOfDay(Qt::UTC).toString(Qt::ISODateWithMs) },
            { u"exifInfo"_s, exif } });
    }
    return json(result);
}

std::optional<Response> FakeImmich::answer(const SeenRequest &request) const
{
    const QString path = QString::fromUtf8(request.path());
    if (serverDown || dropped.contains(path)) {
        Response response;
        response.drop = true;
        return response;
    }
    const auto delayed = [&](Response response) {
        response.delayMs = delays.value(path);
        return response;
    };
    if (path == u"/api/server/version"_s) {
        return delayed(shape == Shape::Flat
                ? json(QJsonObject { { u"major"_s, 3 }, { u"minor"_s, 1 }, { u"patch"_s, 0 } })
                : json(QJsonObject { { u"major"_s, 3 }, { u"minor"_s, 4 }, { u"patch"_s, 2 } }));
    }
    if (request.headers.value("x-api-key") != key.toUtf8())
        return delayed(error(401, u"Invalid API key"_s));
    const auto need = [&](const QString &permission) { return permissions.contains(permission); };
    const QUrlQuery query(QUrl(QString::fromUtf8(request.target)));
    if (path == u"/api/search/random"_s && request.method == "POST") {
        if (!need(u"asset.read"_s))
            return delayed(error(403, u"Missing permission: asset.read"_s));
        return delayed(search(QJsonDocument::fromJson(request.body).object()));
    }
    if (path == u"/api/albums"_s) {
        if (!need(u"album.read"_s))
            return delayed(error(403, u"Missing permission: album.read"_s));
        QJsonArray result;
        for (const auto &[id, name] : albums) {
            int count = 0;
            for (const FakeAsset &asset : assets)
                count += asset.albums.contains(id) ? 1 : 0;
            result.append(QJsonObject {
                { u"id"_s, id }, { u"albumName"_s, name }, { u"assetCount"_s, count } });
        }
        return delayed(json(result));
    }
    if (path == u"/api/tags"_s) {
        if (!need(u"tag.read"_s))
            return delayed(error(403, u"Missing permission: tag.read"_s));
        QJsonArray result;
        for (const auto &[id, value] : tags) {
            result.append(QJsonObject {
                { u"id"_s, id }, { u"value"_s, value }, { u"name"_s, value.section(u'/', -1) } });
        }
        return delayed(json(result));
    }
    if (path == u"/api/people"_s) {
        if (!need(u"person.read"_s))
            return delayed(error(403, u"Missing permission: person.read"_s));
        const int page = qMax(1, query.queryItemValue(u"page"_s).toInt());
        const int size = qMin(peoplePageSize, qMax(1, query.queryItemValue(u"size"_s).toInt()));
        QJsonArray result;
        for (qsizetype i = qsizetype(page - 1) * size; i < people.size() && result.size() < size;
            ++i) {
            result.append(QJsonObject { { u"id"_s, people[i].id }, { u"name"_s, people[i].name },
                { u"isHidden"_s, people[i].hidden } });
        }
        return delayed(json(QJsonObject { { u"people"_s, result }, { u"total"_s, people.size() },
            { u"hasNextPage"_s, qsizetype(page) * size < people.size() } }));
    }
    if (path == u"/api/faces"_s) {
        if (!need(u"face.read"_s))
            return delayed(error(403, u"Missing permission: face.read"_s));
        return delayed(json(QJsonArray { QJsonObject { { u"imageWidth"_s, 64 },
            { u"imageHeight"_s, 36 }, { u"boundingBoxX1"_s, 16 }, { u"boundingBoxY1"_s, 9 },
            { u"boundingBoxX2"_s, 32 }, { u"boundingBoxY2"_s, 27 } } }));
    }
    static const QRegularExpression media(
        u"^/api/assets/([^/]+)/(thumbnail|video/playback|original)$"_s);
    const QRegularExpressionMatch match = media.match(path);
    if (match.hasMatch()) {
        if (!need(u"asset.view"_s))
            return delayed(error(403, u"Missing permission: asset.view"_s));
        const QString kind = match.captured(2);
        for (const FakeAsset &asset : assets) {
            if (asset.id != match.captured(1))
                continue;
            const QString size = query.queryItemValue(u"size"_s);
            Response response;
            if (kind == u"thumbnail"_s && size == u"fullsize"_s) {
                response.status = 302;
                response.headers = { { "Location",
                    asset.webSupported
                        ? u"/api/assets/%1/original"_s.arg(asset.id).toUtf8()
                        : u"/api/assets/%1/thumbnail?size=preview"_s.arg(asset.id).toUtf8() } };
                return delayed(response);
            }
            if (kind == u"thumbnail"_s && size != u"preview"_s)
                return delayed(error(400, u"size must be preview or fullsize"_s));
            if (kind == u"original"_s && !need(u"asset.download"_s))
                return delayed(error(403, u"Missing permission: asset.download"_s));
            response.headers
                = { { "Content-Type", kind == u"video/playback"_s ? "video/mp4" : "image/bmp" } };
            if (kind == u"video/playback"_s) {
                response.body = QByteArray(1024, 'v');
            } else if (asset.size.isEmpty()) {
                response.headers = { { "Content-Type", "image/png" } };
                response.body = picture();
            } else {
                // The preview: scaled down to previewSide on its long side.
                const int side = std::max(asset.size.width(), asset.size.height());
                const QSize shown = kind == u"original"_s || side <= previewSide
                    ? asset.size
                    : asset.size.scaled(previewSide, previewSide, Qt::KeepAspectRatio);
                response.body = sizedPicture(shown);
            }
            return delayed(response);
        }
        return delayed(error(404, u"Asset not found"_s));
    }
    return std::nullopt;
}

} // namespace fake
