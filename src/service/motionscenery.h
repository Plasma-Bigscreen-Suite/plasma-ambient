// Motion scenery during a session: with `scenery` = motion, the chosen scene (the catalogue's
// first when none is chosen) plays instead of the photos, muted and looping, streamed through
// memory (StreamRelay) or played from its offline copy. The photos take over when it cannot play
// smoothly (motionguard.h) and motion is tried again later; with `motion` = none the photos show,
// as footage cannot be kept still.
//
// A motion session is an ordinary Ambient session (state `active`): idle start, any key, the lock
// and updates treat it as they treat the photos.
#pragma once

#include "motionguard.h"
#include "ports.h"
#include "scenery.h"
#include "settings.h"
#include "viewmodel.h"

#include <QObject>
#include <QTimer>
#include <QUrl>

namespace ambient {

class Controller;
class OfflineStore;
class StreamRelay;
class ViewBridge;

// The shipped catalogue (data/scenery.json, compiled in); in a test build,
// PLASMA_AMBIENT_SCENERY may name another file. Empty, with a warning, when it is not valid.
Catalogue loadCatalogue(const QStringList &origins);

class MotionScenery : public QObject {
    Q_OBJECT
public:
    MotionScenery(const Catalogue &catalogue, StreamRelay &relay, OfflineStore &offline,
        ViewBridge &bridge, Controller &controller, const Clock &clock, QObject *parent = nullptr);

    const Catalogue &catalogue() const { return m_catalogue; }
    StreamRelay &relay() const { return m_relay; }
    OfflineStore &offline() const { return m_offline; }
    QSize screenPixels() const { return m_screen; }
    const MotionGuard &guard() const { return m_guard; }

    void setSettings(const Settings &settings);
    // The output's physical pixel size, for the copy to play.
    void setScreenPixels(QSize pixels);
    // A session started or ended.
    void setActive(bool active);

    // The scene in use: the chosen one, else the catalogue's first; nullptr when there is none.
    const Scene *scene() const;
    // The copy that plays on this screen: the offline one when it is downloaded and not taller
    // than the guard allows, else the stream's. nullopt when none can play.
    std::optional<Rendition> rendition(const Scene &scene) const;
    // Whether a session would show footage now.
    bool available() const;
    // Whether the photos show (or would, outside a session) rather than the footage.
    bool showsPhotos() const { return m_photos; }
    // Footage is on screen (or starting).
    bool playing() const { return !m_local.isEmpty(); }
    QUrl source() const;
    FootageStatus status() const;

    // Checks the playback, or whether the wait after a failure is over; the check timer calls it
    // every second.
    void check();

Q_SIGNALS:
    // Whether the photos are to show during the session (false: the footage shows).
    void photosWanted(bool photos);

private:
    void play();
    void stop();
    void failed(MotionFailure failure);
    void publish();

    const Catalogue &m_catalogue;
    StreamRelay &m_relay;
    OfflineStore &m_offline;
    ViewBridge &m_bridge;
    Controller &m_controller;
    const Clock &m_clock;
    Settings m_settings;
    QSize m_screen;
    MotionGuard m_guard;
    PlaybackWatch m_watch;
    bool m_active = false;
    bool m_photos = true;
    QUrl m_local; // what the player reads
    bool m_streamed = false;
    int m_height = 0; // of the copy playing
    QTimer m_checkTimer;
};

} // namespace ambient
