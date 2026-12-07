#include "media.h"

#include <QJsonArray>

namespace ambient {

using namespace Qt::StringLiterals;

QJsonObject MediaItem::details() const
{
    QJsonArray boxes;
    for (const QRectF &face : faces)
        boxes.append(QJsonArray { face.x(), face.y(), face.width(), face.height() });
    QJsonObject details;
    details.insert(u"source_id"_s, sourceId);
    details.insert(u"kind"_s, kind);
    details.insert(u"title"_s, title);
    details.insert(u"region"_s, region);
    details.insert(u"attribution"_s, attribution);
    details.insert(u"width"_s, size.width());
    details.insert(u"height"_s, size.height());
    if (measured)
        details.insert(u"measured"_s, true);
    details.insert(u"faces"_s, boxes);
    details.insert(u"source_url"_s, sourceUrl.toString());
    return details;
}

MediaItem MediaItem::fromDetails(const QString &key, const QJsonObject &details)
{
    MediaItem item;
    item.key = key;
    item.sourceId = details.value("source_id"_L1).toString();
    item.kind = details.value("kind"_L1).toString() == "video"_L1 ? u"video"_s : u"image"_s;
    item.sourceUrl = QUrl(details.value("source_url"_L1).toString());
    item.title = details.value("title"_L1).toString();
    item.region = details.value("region"_L1).toString();
    item.attribution = details.value("attribution"_L1).toString();
    item.size = QSize(details.value("width"_L1).toInt(), details.value("height"_L1).toInt());
    item.measured = details.value("measured"_L1).toBool();
    for (const QJsonValue &value : details.value("faces"_L1).toArray()) {
        const QJsonArray box = value.toArray();
        if (box.size() == 4)
            item.faces.append(
                QRectF(box[0].toDouble(), box[1].toDouble(), box[2].toDouble(), box[3].toDouble()));
    }
    return item;
}

} // namespace ambient
