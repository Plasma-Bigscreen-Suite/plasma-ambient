// Scenic collections and the two sources whose licences allow caching and showing pictures:
// Wikimedia Commons (featured pictures, by category) and the NASA Image and Video Library.
// Only definitions ship with Ambient; the pictures are fetched.
#pragma once

#include "media.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace ambient {

struct Collection {
    QString id;
    QString name;
    QStringList categories; // Commons categories, without the "Category:" prefix
    QStringList nasaQueries;
};

// Every collection, "all" first. "seasonal" changes its categories with the month.
const QList<Collection> &scenicCollections();
QStringList collectionIds();
const Collection *findCollection(const QString &id);

// The Commons categories and NASA queries of a collection in a month (1..12).
QStringList categoriesFor(const QString &id, int month);
QStringList nasaQueriesFor(const QString &id);

// The User-Agent sent to every public API: the program and where it comes from, nothing personal.
QByteArray userAgent();

QUrl commonsQueryUrl(const QUrl &api, const QString &category, const QString &continueToken,
    int width = 3840, int limit = 50);

struct ScenicPage {
    QList<MediaItem> items;
    QString next; // the token or page of the next request; empty when there is none
    int refused = 0; // items left out for their licence
};

// Pictures narrower than minimumWidth or not in landscape shape are left out, as are licences
// outside the allow-list.
ScenicPage parseCommons(const QJsonObject &response, int minimumWidth = 1920);

QUrl nasaSearchUrl(const QUrl &api, const QString &query, const QString &mediaType, int page);
ScenicPage parseNasaSearch(const QJsonObject &response);
QUrl nasaAssetUrl(const QUrl &api, const QString &nasaId);
// The file to download from an asset listing: a large JPEG for an image (the original first when
// `original`: NASA lists no sizes, and its large copy is often under 4K), a medium MP4 for a
// video. Always https. Empty when none fits.
QUrl pickNasaFile(const QJsonObject &asset, const QString &kind, bool original = false);

} // namespace ambient
