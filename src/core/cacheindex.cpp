#include "cacheindex.h"

#include <QJsonArray>
#include <QRegularExpression>

#include <algorithm>

namespace ambient {

using namespace Qt::StringLiterals;

bool validCacheKey(const QString &key)
{
    static const QRegularExpression shape(u"^[A-Za-z0-9_-][A-Za-z0-9_.-]{0,127}$"_s);
    return shape.match(key).hasMatch();
}

void CacheIndex::put(const QString &key, qint64 bytes, qint64 now, const QJsonObject &details)
{
    remove(key);
    m_entries.insert(key, CacheEntry { key, bytes, now, details });
    m_total += bytes;
}

bool CacheIndex::touch(const QString &key, qint64 now)
{
    auto it = m_entries.find(key);
    if (it == m_entries.end())
        return false;
    it->lastUsed = now;
    return true;
}

void CacheIndex::remove(const QString &key)
{
    auto it = m_entries.find(key);
    if (it == m_entries.end())
        return;
    m_total -= it->bytes;
    m_entries.erase(it);
}

QStringList CacheIndex::keys(const QString &prefix) const
{
    QStringList found;
    for (const CacheEntry &entry : m_entries) {
        if (entry.key.startsWith(prefix))
            found.append(entry.key);
    }
    found.sort();
    return found;
}

QStringList CacheIndex::evict(qint64 limit, const QSet<QString> &keep)
{
    QList<CacheEntry> order = m_entries.values();
    std::sort(order.begin(), order.end(), [](const CacheEntry &a, const CacheEntry &b) {
        return a.lastUsed != b.lastUsed ? a.lastUsed < b.lastUsed : a.key < b.key;
    });
    QStringList evicted;
    for (const CacheEntry &entry : std::as_const(order)) {
        if (m_total <= limit)
            break;
        if (keep.contains(entry.key))
            continue;
        remove(entry.key);
        evicted.append(entry.key);
    }
    return evicted;
}

QJsonObject CacheIndex::toJson() const
{
    QJsonArray entries;
    for (const QString &key : keys()) {
        const CacheEntry &entry = m_entries[key];
        entries.append(QJsonObject { { u"key"_s, entry.key }, { u"bytes"_s, entry.bytes },
            { u"last_used"_s, entry.lastUsed }, { u"details"_s, entry.details } });
    }
    return QJsonObject { { u"version"_s, 1 }, { u"entries"_s, entries } };
}

CacheIndex CacheIndex::fromJson(const QJsonObject &json)
{
    CacheIndex index;
    for (const QJsonValue &value : json.value("entries"_L1).toArray()) {
        const QJsonObject object = value.toObject();
        const QString key = object.value("key"_L1).toString();
        const double bytes = object.value("bytes"_L1).toDouble(-1);
        const double lastUsed = object.value("last_used"_L1).toDouble(-1);
        if (!validCacheKey(key) || bytes < 0 || lastUsed < 0)
            continue;
        index.put(key, static_cast<qint64>(bytes), static_cast<qint64>(lastUsed),
            object.value("details"_L1).toObject());
    }
    return index;
}

} // namespace ambient
