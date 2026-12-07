// The media cache in ~/.cache/plasma-ambient: files under media/ (directory 0700, files 0600)
// and index.json. Everything shown comes from here, so the slideshow plays offline.
#pragma once

#include "cacheindex.h"
#include "ports.h"

#include <QSet>
#include <QString>
#include <QStringList>

namespace ambient {

class MediaCache {
public:
    MediaCache(const QString &directory, const Clock &clock);

    static QString defaultDirectory();

    // Reads the index, then makes files and index agree: files the index does not list and
    // entries whose file is gone are dropped.
    void load();
    bool save() const;

    // Creates media/ (0700). false when it cannot.
    bool prepare() const;
    QString filePath(const QString &key) const;

    // Records a file that was just written to filePath(key).
    void add(const QString &key, const QJsonObject &details);
    void touch(const QString &key);
    // New details for an entry; its size and last use stay.
    void setDetails(const QString &key, const QJsonObject &details);
    void remove(const QString &key);
    bool contains(const QString &key) const;
    QJsonObject details(const QString &key) const;
    QStringList keys(const QString &prefix = QString()) const;
    qint64 totalBytes() const;

    // Removes least recently used entries until the total is at most `limit` bytes; `keep` (what
    // is on screen) stays. Returns the removed keys.
    QStringList evict(qint64 limit, const QSet<QString> &keep);
    void purgePrefix(const QString &prefix);

private:
    QString mediaDirectory() const;
    QString indexPath() const;
    qint64 now() const;

    QString m_directory;
    const Clock &m_clock;
    CacheIndex m_index;
};

} // namespace ambient
