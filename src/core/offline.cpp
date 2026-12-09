#include "offline.h"

#include <QJsonArray>
#include <QRegularExpression>

#include <algorithm>

namespace ambient {

using namespace Qt::StringLiterals;

void OfflineIndex::put(const OfflineEntry &entry)
{
    m_entries.insert(entry.scene, entry);
}

void OfflineIndex::remove(const QString &scene)
{
    m_entries.remove(scene);
}

QStringList OfflineIndex::scenes() const
{
    QStringList scenes = m_entries.keys();
    scenes.sort();
    return scenes;
}

qint64 OfflineIndex::totalBytes() const
{
    qint64 total = 0;
    for (const OfflineEntry &entry : m_entries)
        total += entry.bytes;
    return total;
}

QJsonObject OfflineIndex::toJson() const
{
    QJsonArray entries;
    for (const QString &scene : scenes()) {
        const OfflineEntry &entry = m_entries[scene];
        entries.append(QJsonObject { { u"scene"_s, entry.scene }, { u"file"_s, entry.file },
            { u"url"_s, entry.url.toString() }, { u"bytes"_s, entry.bytes },
            { u"height"_s, entry.height }, { u"codec"_s, entry.codec },
            { u"saved_at"_s, entry.savedAt } });
    }
    return { { u"version"_s, 1 }, { u"entries"_s, entries } };
}

OfflineIndex OfflineIndex::fromJson(const QJsonObject &json)
{
    OfflineIndex index;
    for (const QJsonValue &value : json.value("entries"_L1).toArray()) {
        const QJsonObject object = value.toObject();
        OfflineEntry entry;
        entry.scene = object.value("scene"_L1).toString();
        entry.file = object.value("file"_L1).toString();
        entry.url = QUrl(object.value("url"_L1).toString());
        entry.bytes = qint64(object.value("bytes"_L1).toDouble());
        entry.height = object.value("height"_L1).toInt();
        entry.codec = object.value("codec"_L1).toString();
        entry.savedAt = qint64(object.value("saved_at"_L1).toDouble());
        if (entry.bytes > 0
            && entry.file == offlineFileName(entry.scene, entry.height, entry.codec))
            index.put(entry);
    }
    return index;
}

QString offlineFileName(const QString &scene, int height, const QString &codec)
{
    static const QRegularExpression id(u"^[a-z0-9-]{1,64}$"_s);
    static const QRegularExpression name(u"^[a-z0-9]{1,8}$"_s);
    if (!id.match(scene).hasMatch() || !name.match(codec).hasMatch() || height <= 0)
        return { };
    return u"%1-%2p.%3.webm"_s.arg(scene).arg(height).arg(codec);
}

Room roomFor(qint64 bytes, qint64 stored, qint64 available)
{
    if (stored + bytes > kMaxOfflineBytes)
        return Room::TooLarge;
    return available - bytes < kKeepFreeBytes ? Room::DiskFull : Room::Ok;
}

QString byteSize(qint64 bytes)
{
    const qint64 megabytes = std::max<qint64>(1, (bytes + (1 << 19)) >> 20);
    if (megabytes < 1024)
        return u"%1 MB"_s.arg(megabytes);
    return u"%1 GB"_s.arg(QString::number(megabytes / 1024.0, 'f', 1));
}

} // namespace ambient
