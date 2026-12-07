#include "mediacache.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QSaveFile>
#include <QStandardPaths>

Q_LOGGING_CATEGORY(lcCache, "ambient.cache")

namespace ambient {

MediaCache::MediaCache(const QString &directory, const Clock &clock)
    : m_directory(directory), m_clock(clock)
{
}

QString MediaCache::defaultDirectory()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
        + QStringLiteral("/plasma-ambient");
}

QString MediaCache::mediaDirectory() const
{
    return m_directory + QStringLiteral("/media");
}

QString MediaCache::indexPath() const
{
    return m_directory + QStringLiteral("/index.json");
}

qint64 MediaCache::now() const
{
    return m_clock.now().toSecsSinceEpoch();
}

void MediaCache::load()
{
    QFile file(indexPath());
    m_index = file.open(QIODevice::ReadOnly)
        ? CacheIndex::fromJson(QJsonDocument::fromJson(file.readAll()).object())
        : CacheIndex();
    const QDir media(mediaDirectory());
    const QStringList files = media.entryList(QDir::Files | QDir::Hidden);
    for (const QString &name : files) {
        if (!m_index.contains(name)) {
            QFile::remove(media.filePath(name));
            qCInfo(lcCache) << "removed a file the index does not list";
        }
    }
    for (const QString &key : m_index.keys()) {
        if (!files.contains(key))
            m_index.remove(key);
    }
}

bool MediaCache::save() const
{
    QSaveFile file(indexPath());
    const QByteArray json = QJsonDocument(m_index.toJson()).toJson(QJsonDocument::Compact);
    if (!prepare() || !file.open(QIODevice::WriteOnly) || file.write(json) != json.size()
        || !file.commit()) {
        qCWarning(lcCache) << "cannot write the cache index";
        return false;
    }
    return true;
}

bool MediaCache::prepare() const
{
    return QDir().mkpath(mediaDirectory())
        && QFile::setPermissions(
            m_directory, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)
        && QFile::setPermissions(mediaDirectory(),
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}

QString MediaCache::filePath(const QString &key) const
{
    return mediaDirectory() + u'/' + key;
}

void MediaCache::add(const QString &key, const QJsonObject &details)
{
    if (!validCacheKey(key))
        return;
    m_index.put(key, QFileInfo(filePath(key)).size(), now(), details);
}

void MediaCache::setDetails(const QString &key, const QJsonObject &details)
{
    const CacheEntry entry = m_index.entry(key);
    m_index.put(key, entry.bytes, entry.lastUsed, details);
}

void MediaCache::touch(const QString &key)
{
    m_index.touch(key, now());
}

void MediaCache::remove(const QString &key)
{
    m_index.remove(key);
    QFile::remove(filePath(key));
}

bool MediaCache::contains(const QString &key) const
{
    return m_index.contains(key);
}

QJsonObject MediaCache::details(const QString &key) const
{
    return m_index.entry(key).details;
}

QStringList MediaCache::keys(const QString &prefix) const
{
    return m_index.keys(prefix);
}

qint64 MediaCache::totalBytes() const
{
    return m_index.totalBytes();
}

QStringList MediaCache::evict(qint64 limit, const QSet<QString> &keep)
{
    const QStringList removed = m_index.evict(limit, keep);
    for (const QString &key : removed)
        QFile::remove(filePath(key));
    return removed;
}

void MediaCache::purgePrefix(const QString &prefix)
{
    for (const QString &key : m_index.keys(prefix))
        remove(key);
}

} // namespace ambient
