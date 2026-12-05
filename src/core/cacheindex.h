// What the media cache holds: size, last use and the details needed to show an entry offline.
// The cache never grows past its limit; the least recently used entries go first.
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>

namespace ambient {

struct CacheEntry {
    QString key;
    qint64 bytes = 0;
    qint64 lastUsed = 0; // seconds since the epoch
    QJsonObject details; // title, attribution, kind, size, faces: what showing it needs
};

class CacheIndex {
public:
    void put(const QString &key, qint64 bytes, qint64 now, const QJsonObject &details);
    bool touch(const QString &key, qint64 now);
    void remove(const QString &key);
    bool contains(const QString &key) const { return m_entries.contains(key); }
    CacheEntry entry(const QString &key) const { return m_entries.value(key); }
    qint64 totalBytes() const { return m_total; }
    int count() const { return static_cast<int>(m_entries.size()); }

    // Keys starting with `prefix`, sorted.
    QStringList keys(const QString &prefix = QString()) const;

    // Removes least recently used entries until the total is at most `limit` bytes and returns
    // their keys. Entries in `keep` (what is on screen) are never removed.
    QStringList evict(qint64 limit, const QSet<QString> &keep = { });

    QJsonObject toJson() const;
    // Entries that are not well formed are skipped.
    static CacheIndex fromJson(const QJsonObject &json);

private:
    QHash<QString, CacheEntry> m_entries;
    qint64 m_total = 0;
};

// A cache key is used as a file name: only [A-Za-z0-9_.-], 1..128 characters, not starting with
// '.'.
bool validCacheKey(const QString &key);

} // namespace ambient
