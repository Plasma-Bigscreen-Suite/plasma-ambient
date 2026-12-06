// What the QML view shows, as properties. The view decides nothing: every text, transform and
// duration is computed here (and in core), where it is tested.
#pragma once

#include "media.h"
#include "motion.h"
#include "nowplaying.h"
#include "ports.h"
#include "settings.h"

#include <QObject>
#include <QSizeF>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <optional>

namespace ambient {

class ViewBridge : public QObject {
    Q_OBJECT
    // The current slide. `slide` grows by one for every new picture; the view starts the
    // cross-fade to `source` and animates from `from` to `to` over `duration` ms.
    Q_PROPERTY(int slide READ slide NOTIFY slideChanged)
    Q_PROPERTY(bool hasPicture READ hasPicture NOTIFY slideChanged)
    // The slide is a video: the view plays it muted on its video layer.
    Q_PROPERTY(bool video READ video NOTIFY slideChanged)
    Q_PROPERTY(QUrl source READ source NOTIFY slideChanged)
    Q_PROPERTY(QVariantMap from READ from NOTIFY slideChanged)
    Q_PROPERTY(QVariantMap to READ to NOTIFY slideChanged)
    Q_PROPERTY(int duration READ duration NOTIFY slideChanged)
    Q_PROPERTY(int fade READ fade NOTIFY settingsChanged)
    Q_PROPERTY(QString title READ title NOTIFY slideChanged)
    Q_PROPERTY(QString region READ region NOTIFY slideChanged)
    Q_PROPERTY(QString attribution READ attribution NOTIFY slideChanged)
    // Clock, date and burn-in drift, updated once a minute.
    Q_PROPERTY(QString clock READ clock NOTIFY clockChanged)
    Q_PROPERTY(QString date READ date NOTIFY clockChanged)
    Q_PROPERTY(double driftX READ driftX NOTIFY clockChanged)
    Q_PROPERTY(double driftY READ driftY NOTIFY clockChanged)
    Q_PROPERTY(bool showClock READ showClock NOTIFY settingsChanged)
    Q_PROPERTY(bool showDate READ showDate NOTIFY settingsChanged)
    // The playing song: "title — artists", elapsed and length ("" when unknown), progress 0..1.
    // Empty when no music plays or show_music is off. Updated once a second while shown.
    Q_PROPERTY(QString song READ song NOTIFY songChanged)
    Q_PROPERTY(QString songElapsed READ songElapsed NOTIFY songProgressChanged)
    Q_PROPERTY(QString songLength READ songLength NOTIFY songChanged)
    Q_PROPERTY(double songProgress READ songProgress NOTIFY songProgressChanged)
    // Safe area for televisions that crop the picture's edges.
    Q_PROPERTY(double marginX READ marginX NOTIFY layoutChanged)
    Q_PROPERTY(double marginY READ marginY NOTIFY layoutChanged)
    Q_PROPERTY(double unit READ unit NOTIFY layoutChanged)
    // false while the window is not exposed (display off): animations pause.
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)

public:
    ViewBridge(const Clock &clock, Random random, QObject *parent = nullptr);

    int slide() const;
    bool hasPicture() const;
    bool video() const;
    QUrl source() const;
    QVariantMap from() const;
    QVariantMap to() const;
    int duration() const;
    int fade() const;
    QString title() const;
    QString region() const;
    QString attribution() const;
    QString clock() const;
    QString date() const;
    double driftX() const;
    double driftY() const;
    bool showClock() const;
    bool showDate() const;
    QString song() const;
    QString songElapsed() const;
    QString songLength() const;
    double songProgress() const;
    double marginX() const;
    double marginY() const;
    double unit() const;
    bool running() const;

    void setSettings(const Settings &settings);
    void setViewSize(QSizeF size);
    void setRunning(bool running);
    // A picture from the cache. `imageSize` may be empty when not known yet.
    void showPicture(const QString &file, const MediaItem &item);
    void showFallback();
    // Reads the clock again; also called by the minute timer.
    void refreshClock();
    // The players' tracks, in the order they started playing.
    void setTracks(const QList<Track> &tracks);
    // Reads the song's position again; also called by the song timer.
    void refreshSong();

    QSizeF viewSize() const;
    bool clockTimerActive() const;
    bool songTimerActive() const;

Q_SIGNALS:
    void slideChanged();
    void clockChanged();
    void settingsChanged();
    void layoutChanged();
    void runningChanged();
    void songChanged();
    void songProgressChanged();
    // The view could not load the picture; the slideshow moves on.
    void pictureFailed();
    // The view cannot play videos (Qt Multimedia is missing); the slideshow stops fetching them.
    void videoUnavailable();

public Q_SLOTS:
    void reportPictureFailed();
    void reportVideoUnavailable();

private:
    void armClockTimer();
    void updateSong();

    const Clock &m_clock;
    Random m_random;
    Settings m_settings;
    QSizeF m_viewSize { 1920, 1080 };
    bool m_running = false;
    int m_slide = 0;
    bool m_hasPicture = false;
    bool m_video = false;
    bool m_videoUnavailable = false;
    QUrl m_source;
    ItemTransform m_from;
    ItemTransform m_to;
    MediaItem m_item;
    QString m_clockText;
    QString m_dateText;
    QPointF m_drift;
    QTimer m_clockTimer;
    QList<Track> m_tracks;
    std::optional<Track> m_track; // the track shown
    QString m_song;
    QString m_songLength;
    QString m_songElapsed;
    double m_songProgress = 0.0;
    QTimer m_songTimer;
};

} // namespace ambient
