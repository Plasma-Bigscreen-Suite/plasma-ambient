#include "scenic.h"

#include "licence.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QUrlQuery>

namespace ambient {

using namespace Qt::StringLiterals;

namespace {

QStringList featured(std::initializer_list<const char *> subjects)
{
    QStringList categories;
    for (const char *subject : subjects)
        categories.append(u"Featured pictures of "_s + QLatin1StringView(subject));
    return categories;
}

QList<Collection> buildCollections()
{
    // Checked against Commons on 2026-12-05: every category exists and holds files.
    QList<Collection> list = {
        { u"mountains"_s, u"Mountains & national parks"_s,
            featured({ "mountains", "protected areas", "volcanoes", "lakes", "landscapes" }), { } },
        { u"cities"_s, u"Cities & architecture"_s,
            featured({ "cityscapes", "skylines", "buildings", "architecture" }), { } },
        { u"oceans"_s, u"Oceans & coastlines"_s,
            featured({ "coasts", "beaches", "islands", "bodies of water" }), { } },
        { u"forests"_s, u"Forests"_s, featured({ "forests", "trees", "waterfalls" }), { } },
        { u"space"_s, u"Earth & space"_s,
            featured({ "astronomy", "Earth from space", "the Moon" })
                + QStringList { u"Featured pictures taken from satellites"_s },
            { u"earth from space"_s, u"nebula"_s, u"galaxy"_s, u"aurora"_s } },
        { u"landmarks"_s, u"Landmarks"_s,
            featured({ "monuments and memorials", "castles", "palaces", "bridges", "towers" }),
            { } },
        { u"seasonal"_s, u"Seasonal"_s, { }, { } },
    };
    Collection all { u"all"_s, u"Everything"_s, { }, { } };
    for (const Collection &collection : std::as_const(list)) {
        for (const QString &category : collection.categories) {
            if (!all.categories.contains(category))
                all.categories.append(category);
        }
        all.nasaQueries += collection.nasaQueries;
    }
    list.prepend(all);
    return list;
}

QString textOf(const QJsonObject &metadata, const char *field)
{
    return metadata.value(QLatin1StringView(field)).toObject().value("value"_L1).toString();
}

bool mentionsCopyright(const QJsonObject &data)
{
    for (const char *field : { "title", "description", "photographer", "secondary_creator" }) {
        const QString text = data.value(QLatin1StringView(field)).toString();
        if (text.contains(u'©') || text.contains("copyright"_L1, Qt::CaseInsensitive))
            return true;
    }
    return false;
}

QUrl https(QString address)
{
    if (address.startsWith("http://"_L1))
        address.replace(0, 7, u"https://"_s);
    return QUrl(address, QUrl::TolerantMode);
}

} // namespace

const QList<Collection> &scenicCollections()
{
    static const QList<Collection> collections = buildCollections();
    return collections;
}

QStringList collectionIds()
{
    QStringList ids;
    for (const Collection &collection : scenicCollections())
        ids.append(collection.id);
    return ids;
}

const Collection *findCollection(const QString &id)
{
    for (const Collection &collection : scenicCollections()) {
        if (collection.id == id)
            return &collection;
    }
    return nullptr;
}

QStringList categoriesFor(const QString &id, int month)
{
    if (id == "seasonal"_L1) {
        if (month == 12 || month <= 2)
            return featured({ "snow" });
        if (month <= 5)
            return featured({ "flowers", "parks" });
        if (month <= 8)
            return featured({ "beaches", "lakes" });
        return featured({ "forests", "twilights" });
    }
    const Collection *collection = findCollection(id);
    return collection ? collection->categories : QStringList();
}

QStringList nasaQueriesFor(const QString &id)
{
    const Collection *collection = findCollection(id);
    return collection ? collection->nasaQueries : QStringList();
}

QByteArray userAgent()
{
    return QByteArray("plasma-ambient/") + AMBIENT_VERSION
        + " (+https://github.com/Plasma-Bigscreen-Suite/plasma-ambient)";
}

QUrl commonsQueryUrl(
    const QUrl &api, const QString &category, const QString &continueToken, int width, int limit)
{
    QUrl url = api;
    QUrlQuery query;
    query.addQueryItem(u"action"_s, u"query"_s);
    query.addQueryItem(u"generator"_s, u"categorymembers"_s);
    query.addQueryItem(u"gcmtitle"_s, u"Category:"_s + category);
    query.addQueryItem(u"gcmtype"_s, u"file"_s);
    query.addQueryItem(u"gcmlimit"_s, QString::number(limit));
    if (!continueToken.isEmpty())
        query.addQueryItem(u"gcmcontinue"_s, continueToken);
    query.addQueryItem(u"prop"_s, u"imageinfo"_s);
    query.addQueryItem(u"iiprop"_s, u"url|size|mime|extmetadata"_s);
    query.addQueryItem(u"iiurlwidth"_s, QString::number(width));
    query.addQueryItem(u"iiextmetadatafilter"_s,
        u"LicenseShortName|LicenseUrl|License|Artist|Credit|AttributionRequired|"
        "ImageDescription"_s);
    query.addQueryItem(u"format"_s, u"json"_s);
    query.addQueryItem(u"formatversion"_s, u"2"_s);
    url.setQuery(query);
    return url;
}

ScenicPage parseCommons(const QJsonObject &response, int minimumWidth)
{
    ScenicPage page;
    for (const QJsonValue &value :
        response.value("query"_L1).toObject().value("pages"_L1).toArray()) {
        const QJsonObject file = value.toObject();
        const QJsonObject info = file.value("imageinfo"_L1).toArray().at(0).toObject();
        const QString mime = info.value("mime"_L1).toString();
        const int width = info.value("width"_L1).toInt();
        const int height = info.value("height"_L1).toInt();
        if ((mime != "image/jpeg"_L1 && mime != "image/png"_L1) || width < minimumWidth
            || width < height * 1.2)
            continue;
        const QJsonObject metadata = info.value("extmetadata"_L1).toObject();
        const Licence licence
            = checkLicence(textOf(metadata, "LicenseShortName"), textOf(metadata, "License"));
        if (!licence.allowed) {
            ++page.refused;
            continue;
        }
        MediaItem item;
        item.sourceId = QString::number(file.value("pageid"_L1).toInteger());
        item.key = u"commons-"_s + item.sourceId;
        const QString thumb = info.value("thumburl"_L1).toString();
        item.url = QUrl(thumb.isEmpty() ? info.value("url"_L1).toString() : thumb);
        item.size = thumb.isEmpty()
            ? QSize(width, height)
            : QSize(info.value("thumbwidth"_L1).toInt(), info.value("thumbheight"_L1).toInt());
        // The original too, when a picture's 3840 wide copy is not tall enough for a setting
        // that asks for more and the original is not too large to download.
        if (!thumb.isEmpty() && info.value("size"_L1).toInteger() <= kMaxImageBytes) {
            item.fullUrl = QUrl(info.value("url"_L1).toString());
            item.fullSize = QSize(width, height);
        }
        item.title = captionFromFileTitle(file.value("title"_L1).toString());
        QString artist = htmlToText(textOf(metadata, "Artist"), 80);
        if (artist.isEmpty())
            artist = htmlToText(textOf(metadata, "Credit"), 80);
        item.attribution = attributionText(artist, licence.name, u"Wikimedia Commons"_s);
        item.sourceUrl = QUrl(info.value("descriptionshorturl"_L1).toString());
        page.items.append(item);
    }
    page.next = response.value("continue"_L1).toObject().value("gcmcontinue"_L1).toString();
    return page;
}

QUrl nasaSearchUrl(const QUrl &api, const QString &query, const QString &mediaType, int page)
{
    QUrl url = api;
    url.setPath(url.path() + u"/search"_s);
    QUrlQuery items;
    items.addQueryItem(u"q"_s, query);
    items.addQueryItem(u"media_type"_s, mediaType);
    items.addQueryItem(u"page_size"_s, u"50"_s);
    items.addQueryItem(u"page"_s, QString::number(page));
    url.setQuery(items);
    return url;
}

ScenicPage parseNasaSearch(const QJsonObject &response)
{
    ScenicPage page;
    const QJsonObject collection = response.value("collection"_L1).toObject();
    for (const QJsonValue &value : collection.value("items"_L1).toArray()) {
        const QJsonObject data = value.toObject().value("data"_L1).toArray().at(0).toObject();
        const QString id = data.value("nasa_id"_L1).toString();
        const QString type = data.value("media_type"_L1).toString();
        if (id.isEmpty() || (type != "image"_L1 && type != "video"_L1))
            continue;
        if (mentionsCopyright(data)) {
            ++page.refused;
            continue;
        }
        MediaItem item;
        item.sourceId = id;
        item.key = u"nasa-"_s
            + QString::fromLatin1(
                QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
        item.kind = type;
        item.title = htmlToText(data.value("title"_L1).toString(), 100);
        item.region = htmlToText(data.value("location"_L1).toString(), 60);
        const QString center = data.value("center"_L1).toString();
        // NASA names third-party material in secondary_creator; NASA's own carries the centre.
        const QString creator = htmlToText(data.value("secondary_creator"_L1).toString(), 60);
        const QString credit = !creator.isEmpty() ? creator
            : center.isEmpty()                    ? u"NASA"_s
                                                  : u"NASA/"_s + center;
        item.attribution = attributionText(credit, u"Public domain in the US"_s, QString());
        item.sourceUrl = QUrl(u"https://images.nasa.gov/details/"_s + id, QUrl::TolerantMode);
        page.items.append(item);
    }
    for (const QJsonValue &value : collection.value("links"_L1).toArray()) {
        const QJsonObject link = value.toObject();
        if (link.value("rel"_L1).toString() == "next"_L1) {
            page.next = QUrlQuery(QUrl(link.value("href"_L1).toString())).queryItemValue(u"page"_s);
        }
    }
    return page;
}

QUrl nasaAssetUrl(const QUrl &api, const QString &nasaId)
{
    QUrl url = api;
    url.setPath(url.path() + u"/asset/"_s + nasaId);
    return url;
}

QUrl pickNasaFile(const QJsonObject &asset, const QString &kind, bool original)
{
    QStringList files;
    for (const QJsonValue &value :
        asset.value("collection"_L1).toObject().value("items"_L1).toArray())
        files.append(value.toObject().value("href"_L1).toString());
    const QStringList preferred = kind == "video"_L1
        ? QStringList { u"~medium.mp4"_s, u"~large.mp4"_s, u"~mobile.mp4"_s, u"~orig.mp4"_s }
        : original ? QStringList { u"~orig.jpg"_s, u"~large.jpg"_s, u"~medium.jpg"_s }
                   : QStringList { u"~large.jpg"_s, u"~orig.jpg"_s, u"~medium.jpg"_s };
    for (const QString &suffix : preferred) {
        for (const QString &file : std::as_const(files)) {
            if (file.endsWith(suffix))
                return https(file);
        }
    }
    return { };
}

} // namespace ambient
