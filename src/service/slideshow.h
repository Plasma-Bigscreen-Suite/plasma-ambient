// What is on screen during a session: a shuffled walk through the cached items of the chosen
// collection, one new item fetched and downloaded per step, the gradient when nothing is cached.
// Network failures only mean "nothing new this round": the cache keeps playing, and requests
// back off (30 s, 2 min, then every 10 min).
#pragma once

#include "media.h"
#include "playlist.h"
#include "ports.h"
#include "settings.h"

#include <QObject>
#include <QTimer>

namespace ambient {

class Controller;
class MediaCache;
class ScenicClient;
class ViewBridge;

class Slideshow : public QObject {
    Q_OBJECT
public:
    Slideshow(MediaCache &cache, ScenicClient &scenic, ViewBridge &bridge, Controller &controller,
        const Clock &clock, Random random, QObject *parent = nullptr);

    void setSettings(const Settings &settings);
    void setActive(bool active);
    void setExposed(bool exposed);
    void setVideoSupported(bool supported);

    // Shows the next item now; the interval timer calls it too.
    void next();
    // The view could not show the current item: it leaves the cache and the next one shows.
    void pictureFailed();

    QString currentKey() const { return m_current; }
    QStringList playlistItems() const { return m_playlist.items(); }
    int candidates() const { return static_cast<int>(m_candidates.size()); }
    bool busy() const { return m_fetching || m_downloading; }
    bool timerActive() const { return m_timer.isActive(); }
    int intervalMs() const { return m_timer.interval(); }
    qint64 retryAtMs() const { return m_retryAt; }

private:
    void rebuildPlaylist();
    void refill();
    void download();
    void failed();
    void succeeded();
    void show(const QString &key);
    void updateTimer();

    MediaCache &m_cache;
    ScenicClient &m_scenic;
    ViewBridge &m_bridge;
    Controller &m_controller;
    const Clock &m_clock;
    Playlist m_playlist;
    Settings m_settings;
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
    int m_generation = 0; // bumped when the collection changes; stale replies are dropped
};

} // namespace ambient
