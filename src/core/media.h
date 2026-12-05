// One picture or video that Ambient can show, from any source.
#pragma once

#include <QJsonObject>
#include <QList>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QUrl>

namespace ambient {

struct MediaItem {
    QString key; // the cache key; unique across sources ("commons-…", "nasa-…", "immich-…")
    QString sourceId; // the id at the source (page id, nasa_id, asset id)
    QString kind = QStringLiteral("image"); // "image" or "video"
    QUrl url; // where the media is downloaded from; empty when the source must look it up first
    QUrl sourceUrl; // the page that credits the item (Commons file page, NASA details page)
    QString title;
    QString region;
    QString attribution;
    QSize size; // in pixels, when known
    QList<QRectF> faces; // normalised boxes, when known

    // What the cache keeps so the item can be shown offline. The download URL is not kept.
    QJsonObject details() const;
    static MediaItem fromDetails(const QString &key, const QJsonObject &details);
};

} // namespace ambient
