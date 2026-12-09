// What the QML view shows, as properties. The view decides nothing: every text, transform and
// duration is computed here (and in core), where it is tested.
#pragma once

#include "burnin.h"
#include "media.h"
#include "motion.h"
#include "nowplaying.h"
#include "ports.h"
#include "scenery.h"
#include "settings.h"

#include <QColor>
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
    // The size to decode the picture at: large enough for the deepest zoom of its move.
    Q_PROPERTY(QSizeF pictureSize READ pictureSize NOTIFY slideChanged)
    // When the view's size changes during a slide (the compositor gives the fullscreen size after
    // the first picture is planned), the rest of the move is planned again for the new size:
    // `from` is then where the move has got to, and it goes on to `to` over moveDuration ms.
    Q_PROPERTY(int moveDuration READ moveDuration NOTIFY moveChanged)
    Q_PROPERTY(int fade READ fade NOTIFY settingsChanged)
    Q_PROPERTY(QString title READ title NOTIFY slideChanged)
    Q_PROPERTY(QString region READ region NOTIFY slideChanged)
    Q_PROPERTY(QString attribution READ attribution NOTIFY slideChanged)
    // Clock and date, updated once a minute.
    Q_PROPERTY(QString clock READ clock NOTIFY clockChanged)
    Q_PROPERTY(QString date READ date NOTIFY clockChanged)
    // Burn-in protection. The drift: the clock block moves from (driftFromX, driftFromY) to
    // (driftToX, driftToY) over driftDuration ms, then the next minute's stretch follows; the
    // credits move the opposite way.
    Q_PROPERTY(double driftFromX READ driftFromX NOTIFY driftChanged)
    Q_PROPERTY(double driftFromY READ driftFromY NOTIFY driftChanged)
    Q_PROPERTY(double driftToX READ driftToX NOTIFY driftChanged)
    Q_PROPERTY(double driftToY READ driftToY NOTIFY driftChanged)
    Q_PROPERTY(int driftDuration READ driftDuration NOTIFY driftChanged)
    // The places of the clock block and the credits between the insets: 0, 0.5 or 1 across and
    // down, and the matching Qt::AlignLeft, AlignHCenter or AlignRight for their lines.
    Q_PROPERTY(double clockAlignX READ clockAlignX NOTIFY overlayChanged)
    Q_PROPERTY(double clockAlignY READ clockAlignY NOTIFY overlayChanged)
    Q_PROPERTY(int clockTextAlign READ clockTextAlign NOTIFY overlayChanged)
    Q_PROPERTY(double creditsAlignX READ creditsAlignX NOTIFY overlayChanged)
    Q_PROPERTY(double creditsAlignY READ creditsAlignY NOTIFY overlayChanged)
    Q_PROPERTY(int creditsTextAlign READ creditsTextAlign NOTIFY overlayChanged)
    // The edge margin plus the room the drift needs.
    Q_PROPERTY(double insetX READ insetX NOTIFY overlayChanged)
    Q_PROPERTY(double insetY READ insetY NOTIFY overlayChanged)
    // Whether the blocks are on screen; they fade in and out over overlayFade ms (0: at once).
    Q_PROPERTY(bool overlayShown READ overlayShown NOTIFY overlayChanged)
    Q_PROPERTY(int overlayFade READ overlayFade NOTIFY overlayChanged)
    // The text colour and the scrims behind the two blocks.
    Q_PROPERTY(QColor textColor READ textColor NOTIFY overlayChanged)
    Q_PROPERTY(QColor clockScrim READ clockScrim NOTIFY overlayChanged)
    Q_PROPERTY(QColor creditsScrim READ creditsScrim NOTIFY overlayChanged)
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
    // Where the video item sits and how it pans (scenery.h ScenePan): {"x", "y", "width",
    // "height", "toX", "sweepMs"} in view pixels; sweepMs 0 keeps it at x. A cached video fills
    // the view.
    Q_PROPERTY(QVariantMap pan READ pan NOTIFY panChanged)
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
    QSizeF pictureSize() const;
    int moveDuration() const;
    int fade() const;
    QString title() const;
    QString region() const;
    QString attribution() const;
    QString clock() const;
    QString date() const;
    double driftFromX() const;
    double driftFromY() const;
    double driftToX() const;
    double driftToY() const;
    int driftDuration() const;
    double clockAlignX() const;
    double clockAlignY() const;
    int clockTextAlign() const;
    double creditsAlignX() const;
    double creditsAlignY() const;
    int creditsTextAlign() const;
    double insetX() const;
    double insetY() const;
    bool overlayShown() const;
    int overlayFade() const;
    QColor textColor() const;
    QColor clockScrim() const;
    QColor creditsScrim() const;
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
    QVariantMap pan() const;
    // The slide is motion scenery.
    bool scene() const { return m_scene; }

    void setSettings(const Settings &settings);
    // The view's size in logical pixels, and its device pixel ratio.
    void setViewSize(QSizeF size, double devicePixelRatio = 1.0);
    void setRunning(bool running);
    // A picture from the cache. `imageSize` may be empty when not known yet.
    void showPicture(const QString &file, const MediaItem &item);
    void showFallback();
    // Motion scenery: `source` is the stream (or the offline copy), `item` its credits and size.
    void showScene(const QUrl &source, const MediaItem &item);
    // Reads the clock again; also called by the minute timer.
    void refreshClock();
    // The players' tracks, in the order they started playing.
    void setTracks(const QList<Track> &tracks);
    // Reads the song's position again; also called by the song timer.
    void refreshSong();
    // Moves the blocks if it is time; also called by the overlay timer.
    void refreshOverlay();

    QSizeF viewSize() const;
    bool clockTimerActive() const;
    bool songTimerActive() const;
    bool overlayTimerActive() const;
    const OverlayPlan &overlay() const;

Q_SIGNALS:
    void slideChanged();
    void moveChanged();
    void clockChanged();
    void settingsChanged();
    void layoutChanged();
    void runningChanged();
    void songChanged();
    void songProgressChanged();
    void driftChanged();
    void overlayChanged();
    // The view could not load the picture; the slideshow moves on.
    void pictureFailed();
    // The view cannot play videos (Qt Multimedia is missing); the slideshow stops fetching them.
    void videoUnavailable();
    void panChanged();
    // Motion scenery: a frame reached the screen, or the player failed.
    void sceneFrame();
    void sceneFailed();

public Q_SLOTS:
    void reportPictureFailed();
    void reportVideoUnavailable();
    // Every frame the video layer gets, for the smoothness check.
    void reportVideoFrame();

private:
    void planTransforms(double progress);
    void planPan();
    void armClockTimer();
    void armOverlayTimer();
    void overlayUpdated();
    void updateSong();
    double driftAmplitude() const;

    const Clock &m_clock;
    Random m_random;
    Settings m_settings;
    QSizeF m_viewSize { 1920, 1080 };
    bool m_running = false;
    int m_slide = 0;
    bool m_hasPicture = false;
    bool m_video = false;
    bool m_videoUnavailable = false;
    bool m_scene = false;
    ScenePan m_pan;
    QUrl m_source;
    ItemTransform m_from;
    ItemTransform m_to;
    QSizeF m_pictureSize;
    MotionPath m_path;
    qint64 m_slideStartMs = 0;
    int m_moveDuration = 0;
    double m_devicePixelRatio = 1.0;
    MediaItem m_item;
    QString m_clockText;
    QString m_dateText;
    QPointF m_driftFrom;
    QPointF m_driftTo;
    int m_driftDuration = 0;
    QTimer m_clockTimer;
    OverlayPlan m_overlay;
    QTimer m_overlayTimer;
    QList<Track> m_tracks;
    std::optional<Track> m_track; // the track shown
    QString m_song;
    QString m_songLength;
    QString m_songElapsed;
    double m_songProgress = 0.0;
    QTimer m_songTimer;
};

} // namespace ambient
