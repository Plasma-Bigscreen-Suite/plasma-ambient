// What the QML view shows, as properties. The view decides nothing: every text, transform and
// duration is computed here (and in core), where it is tested.
#pragma once

#include "media.h"
#include "motion.h"
#include "ports.h"
#include "settings.h"

#include <QObject>
#include <QSizeF>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

namespace ambient {

class ViewBridge : public QObject {
    Q_OBJECT
    // The current slide. `slide` grows by one for every new picture; the view starts the
    // cross-fade to `source` and animates from `from` to `to` over `duration` ms.
    Q_PROPERTY(int slide READ slide NOTIFY slideChanged)
    Q_PROPERTY(bool hasPicture READ hasPicture NOTIFY slideChanged)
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

    QSizeF viewSize() const;
    bool clockTimerActive() const;

Q_SIGNALS:
    void slideChanged();
    void clockChanged();
    void settingsChanged();
    void layoutChanged();
    void runningChanged();
    // The view could not load the picture; the slideshow moves on.
    void pictureFailed();

public Q_SLOTS:
    void reportPictureFailed();

private:
    void armClockTimer();

    const Clock &m_clock;
    Random m_random;
    Settings m_settings;
    QSizeF m_viewSize { 1920, 1080 };
    bool m_running = false;
    int m_slide = 0;
    bool m_hasPicture = false;
    QUrl m_source;
    ItemTransform m_from;
    ItemTransform m_to;
    MediaItem m_item;
    QString m_clockText;
    QString m_dateText;
    QPointF m_drift;
    QTimer m_clockTimer;
};

} // namespace ambient
