// One picture or video that Ambient can show, from any source.
#pragma once

#include <QJsonObject>
#include <QList>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QUrl>

namespace ambient {

// The largest file downloaded for one picture or video.
inline constexpr qint64 kMaxImageBytes = 40LL << 20;
inline constexpr qint64 kMaxVideoBytes = 200LL << 20;

struct MediaItem {
    QString key; // the cache key; unique across sources ("commons-…", "nasa-…", "immich-…")
    QString sourceId; // the id at the source (page id, nasa_id, asset id)
    QString kind = QStringLiteral("image"); // "image" or "video"
    QUrl url; // where the media is downloaded from; empty when the source must look it up first
    QUrl sourceUrl; // the page that credits the item (Commons file page, NASA details page)
    QString title;
    QString region;
    QString attribution;
    QSize size; // of the file downloaded from `url`, in pixels, when known
    // A larger rendition than `url`, when the source offers one (Commons: the original file, when
    // it is not too large to download); not kept in the cache.
    QUrl fullUrl;
    QSize fullSize;
    // The size was read from the downloaded file itself, not taken from the source's word.
    bool measured = false;
    QList<QRectF> faces; // normalised boxes, when known

    // What the cache keeps so the item can be shown offline. The download URL is not kept.
    QJsonObject details() const;
    static MediaItem fromDetails(const QString &key, const QJsonObject &details);
};

} // namespace ambient
