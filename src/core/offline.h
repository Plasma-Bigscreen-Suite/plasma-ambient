// Scenes downloaded for offline use, on the viewer's explicit request in the settings window, and
// only there. They live in their own folder with their own index and their own limits: they are
// not part of the photo cache, do not count against cache_limit_mb, are never evicted by it and
// never evict a photo. They stay until the viewer removes them (or uninstalls Ambient).
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace ambient {

// At most this much in all, and a download must leave at least kKeepFreeBytes free on the disk.
inline constexpr qint64 kMaxOfflineBytes = 16LL << 30;
inline constexpr qint64 kKeepFreeBytes = 2LL << 30;

struct OfflineEntry {
    QString scene;
    QString file; // the file name in the folder: "<scene>-<height>p.<codec>.webm"
    QUrl url; // what was downloaded
    qint64 bytes = 0;
    int height = 0;
    QString codec;
    qint64 savedAt = 0; // seconds since the epoch
};

class OfflineIndex {
public:
    void put(const OfflineEntry &entry);
    void remove(const QString &scene);
    bool contains(const QString &scene) const { return m_entries.contains(scene); }
    OfflineEntry entry(const QString &scene) const { return m_entries.value(scene); }
    QStringList scenes() const; // sorted
    qint64 totalBytes() const;

    QJsonObject toJson() const;
    // Entries that are not well formed are skipped.
    static OfflineIndex fromJson(const QJsonObject &json);

private:
    QHash<QString, OfflineEntry> m_entries;
};

// The file name for a scene's copy; empty when the scene id or codec is not of the catalogue's
// shape.
QString offlineFileName(const QString &scene, int height, const QString &codec);

enum class Room { Ok, TooLarge, DiskFull };

// Whether a download of `bytes` fits: the offline total stays within kMaxOfflineBytes (`stored`
// is what is there already) and the disk keeps kKeepFreeBytes (`available` on it now).
Room roomFor(qint64 bytes, qint64 stored, qint64 available);

// "123 MB", "1.5 GB".
QString byteSize(qint64 bytes);

} // namespace ambient
