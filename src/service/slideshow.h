// What is on screen during a session: a shuffled walk through the cached items of the chosen
// source (a scenic collection, or the Immich photos the filters choose), one new item fetched and
// downloaded per step, the gradient when nothing is cached.
// min_resolution and picture_shape leave out pictures too small or not panoramas (resolution.h):
// known sizes at the source, the rest measured once downloaded; with too few left, all show
// (PictureCounts).
// Network failures only mean "nothing new this round": the cache keeps playing, and requests
// back off (30 s, 2 min, then every 10 min).
#pragma once

#include "media.h"
#include "playlist.h"
#include "ports.h"
#include "resolution.h"
#include "settings.h"

#include <QObject>
#include <QTimer>

namespace ambient {

class Controller;
class ImmichClient;
class MediaCache;
class ScenicClient;
class ViewBridge;

class Slideshow : public QObject {
    Q_OBJECT
public:
    Slideshow(MediaCache &cache, ScenicClient &scenic, ImmichClient &immich, ViewBridge &bridge,
        Controller &controller, const Clock &clock, Random random, QObject *parent = nullptr);

    void setSettings(const Settings &settings);
    // The Immich server in use; empty when none is set up. Cached Immich items of another server
    // or another filter set leave the cache.
    void setImmichServer(const QUrl &server);
    void setActive(bool active);
    void setExposed(bool exposed);
    void setVideoSupported(bool supported);
    bool videoSupported() const { return m_videoSupported; }
    // The output's size in physical pixels, for min_resolution = screen and for how large a
    // picture is fetched.
    void setScreenPixels(QSize pixels);
    QSize screenPixels() const;
    PictureCounts counts() const { return m_counts; }

    // Shows the next item now; the interval timer calls it too.
    void next();
    // The view could not show the current item: it leaves the cache and the next one shows.
    void pictureFailed();
    // Empties the cache, all but what is on screen; new items are fetched as usual.
    void clearCache();

    QString currentKey() const { return m_current; }
    QStringList playlistItems() const { return m_playlist.items(); }
    int candidates() const { return static_cast<int>(m_candidates.size()); }
    bool busy() const { return m_fetching || m_downloading; }
    bool timerActive() const { return m_timer.isActive(); }
    int intervalMs() const { return m_timer.interval(); }
    qint64 retryAtMs() const { return m_retryAt; }

Q_SIGNALS:
    void countsChanged();

private:
    bool immich() const;
    QByteArray immichIdentity() const;
    void restart();
    void purgeOtherImmichItems();
    void rebuildPlaylist();
    void fetched(bool ok, const QList<MediaItem> &items);
    void store(const MediaItem &item, const QString &collection);
    void refill();
    void download();
    void failed();
    void succeeded();
    void show(const QString &key);
    void updateTimer();
    MinResolution minResolution() const;
    PictureFilter filter() const;

    MediaCache &m_cache;
    ScenicClient &m_scenic;
    ImmichClient &m_immich;
    ViewBridge &m_bridge;
    Controller &m_controller;
    const Clock &m_clock;
    Playlist m_playlist;
    Settings m_settings;
    QUrl m_immichServer;
    bool m_settingsKnown = false;
    bool m_serverKnown = false;
    QTimer m_timer;
    QList<MediaItem> m_candidates;
    QString m_current;
    bool m_active = false;
    bool m_exposed = false;
    bool m_videoSupported = true;
    bool m_fetching = false;
    bool m_downloading = false;
    bool m_showingFallback = false;
    int m_failures = 0;
    qint64 m_retryAt = 0;
    int m_generation = 0; // bumped when the source changes; stale replies are dropped
    QSize m_screen;
    PictureCounts m_counts;
};

} // namespace ambient
