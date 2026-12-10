// Scenes downloaded for offline use (offline.h): the folder (0700), its index.json, one download
// at a time on the viewer's request, its progress, cancelling it and removing a copy. Only the
// settings window starts or removes one; nothing reaches it from D-Bus, links or Home Assistant.
//
// A download goes to a temporary file beside its final name (QSaveFile) and becomes the copy only
// when exactly the announced number of bytes arrived; cancelled, failed or short, the partial
// file is removed. Like streaming, it is fetched at most kRelayBitsPerSecond.
#pragma once

#include "offline.h"
#include "ports.h"
#include "scenery.h"

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>
#include <memory>

class QNetworkReply;
class QSaveFile;

namespace ambient {

class OfflineStore : public QObject {
    Q_OBJECT
public:
    OfflineStore(const QString &directory, const Clock &clock, const QStringList &origins,
        double bitsPerSecond = 25e6, QObject *parent = nullptr);
    ~OfflineStore() override;

    // The service's folder is $XDG_DATA_HOME/plasma-ambient/offline-scenery: beside the releases,
    // apart from the cache.
    QString directory() const { return m_directory; }

    // Reads the index; entries whose file is gone or has another size are dropped, and files the
    // index does not list (a partial download of a crash) are deleted.
    void load();

    QStringList scenes() const { return m_index.scenes(); }
    bool contains(const QString &scene) const { return m_index.contains(scene); }
    OfflineEntry entry(const QString &scene) const { return m_index.entry(scene); }
    QString filePath(const QString &scene) const;
    qint64 totalBytes() const { return m_index.totalBytes(); }

    // Starts downloading `rendition` of `scene`. false (and why, for the viewer) when another
    // download runs, the scene is already here, the URL is not allowed or there is no room.
    bool download(const QString &scene, const Rendition &rendition, QString *problem);
    // Stops the download in progress; its partial file is removed.
    void cancel();
    // Removes a downloaded copy. false when there was none or it cannot be deleted.
    bool remove(const QString &scene);

    // The scene being downloaded; empty when none is.
    QString downloading() const;
    qint64 received() const { return m_received; }
    qint64 expected() const { return m_expected; }

    // Free bytes on the disk of the folder; tests replace it.
    void setAvailableBytes(std::function<qint64()> available)
    {
        m_available = std::move(available);
    }

Q_SIGNALS:
    void progressChanged();
    // A download ended: `ok`, or why not.
    void finished(const QString &scene, bool ok, const QString &problem);
    // The set of downloaded scenes changed.
    void changed();

private:
    void tick();
    void end(bool ok, const QString &problem);
    bool save() const;
    bool prepare() const;

    QString m_directory;
    const Clock &m_clock;
    QStringList m_origins;
    qint64 m_bytesPerTick;
    OfflineIndex m_index;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    std::unique_ptr<QSaveFile> m_file;
    OfflineEntry m_pending;
    QString m_scene;
    qint64 m_received = 0;
    qint64 m_expected = 0;
    qint64 m_lastDataMs = 0;
    QTimer m_timer;
    std::function<qint64()> m_available;
};

} // namespace ambient
