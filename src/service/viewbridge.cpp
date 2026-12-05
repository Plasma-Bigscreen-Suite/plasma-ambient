#include "viewbridge.h"

#include "drift.h"
#include "viewmodel.h"

#include <QLocale>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcBridge, "ambient.view.bridge")

namespace ambient {

namespace {

QVariantMap toMap(const ItemTransform &transform)
{
    return { { QStringLiteral("width"), transform.width },
        { QStringLiteral("height"), transform.height },
        { QStringLiteral("scale"), transform.scale }, { QStringLiteral("x"), transform.x },
        { QStringLiteral("y"), transform.y } };
}

} // namespace

ViewBridge::ViewBridge(const Clock &clock, Random random, QObject *parent)
    : QObject(parent), m_clock(clock), m_random(std::move(random))
{
    m_clockTimer.setSingleShot(true);
    connect(&m_clockTimer, &QTimer::timeout, this, [this] {
        refreshClock();
        armClockTimer();
    });
    refreshClock();
    m_songTimer.setInterval(1000);
    connect(&m_songTimer, &QTimer::timeout, this, &ViewBridge::refreshSong);
}

int ViewBridge::slide() const
{
    return m_slide;
}

bool ViewBridge::hasPicture() const
{
    return m_hasPicture;
}

bool ViewBridge::video() const
{
    return m_video;
}

QUrl ViewBridge::source() const
{
    return m_source;
}

QVariantMap ViewBridge::from() const
{
    return toMap(m_from);
}

QVariantMap ViewBridge::to() const
{
    return toMap(m_to);
}

int ViewBridge::duration() const
{
    return m_settings.interval() * 1000 + fade();
}

int ViewBridge::fade() const
{
    switch (parseMotion(m_settings.motion())) {
    case Motion::None:
        return 300;
    case Motion::Reduced:
        return 2000;
    case Motion::Full:
        break;
    }
    return 1500;
}

QString ViewBridge::title() const
{
    return m_item.title;
}

QString ViewBridge::region() const
{
    return m_item.region;
}

QString ViewBridge::attribution() const
{
    return m_item.attribution;
}

QString ViewBridge::clock() const
{
    return m_clockText;
}

QString ViewBridge::date() const
{
    return m_dateText;
}

double ViewBridge::driftX() const
{
    return m_drift.x();
}

double ViewBridge::driftY() const
{
    return m_drift.y();
}

bool ViewBridge::showClock() const
{
    return m_settings.showClock();
}

bool ViewBridge::showDate() const
{
    return m_settings.showDate();
}

QString ViewBridge::song() const
{
    return m_song;
}

QString ViewBridge::songElapsed() const
{
    return m_songElapsed;
}

QString ViewBridge::songLength() const
{
    return m_songLength;
}

double ViewBridge::songProgress() const
{
    return m_songProgress;
}

double ViewBridge::marginX() const
{
    return m_viewSize.width() * m_settings.overscan() / 100.0;
}

double ViewBridge::marginY() const
{
    return m_viewSize.height() * m_settings.overscan() / 100.0;
}

double ViewBridge::unit() const
{
    return m_viewSize.height() / 1080.0;
}

bool ViewBridge::running() const
{
    return m_running;
}

QSizeF ViewBridge::viewSize() const
{
    return m_viewSize;
}

bool ViewBridge::clockTimerActive() const
{
    return m_clockTimer.isActive();
}

bool ViewBridge::songTimerActive() const
{
    return m_songTimer.isActive();
}

void ViewBridge::setTracks(const QList<Track> &tracks)
{
    m_tracks = tracks;
    updateSong();
}

void ViewBridge::updateSong()
{
    const Track *track = m_settings.showMusic() ? nowPlaying(m_tracks) : nullptr;
    m_track = track ? std::optional<Track>(*track) : std::nullopt;
    const QString song = track ? songLine(track->title, track->artists) : QString();
    const QString length
        = track && track->sample.lengthUs > 0 ? formatDuration(track->sample.lengthUs) : QString();
    if (song != m_song || length != m_songLength) {
        m_song = song;
        m_songLength = length;
        Q_EMIT songChanged();
    }
    refreshSong();
    if (m_track && m_running)
        m_songTimer.start();
    else
        m_songTimer.stop();
}

void ViewBridge::refreshSong()
{
    QString elapsed;
    double progress = 0.0;
    if (m_track) {
        const qint64 position = positionAt(m_track->sample, m_clock.monotonicMs());
        elapsed = formatDuration(position);
        progress = progressFraction(position, m_track->sample.lengthUs);
    }
    if (elapsed == m_songElapsed && qFuzzyCompare(progress + 1.0, m_songProgress + 1.0))
        return;
    m_songElapsed = elapsed;
    m_songProgress = progress;
    Q_EMIT songProgressChanged();
}

void ViewBridge::setSettings(const Settings &settings)
{
    m_settings = settings;
    Q_EMIT settingsChanged();
    Q_EMIT layoutChanged();
    updateSong();
}

void ViewBridge::setViewSize(QSizeF size)
{
    if (size == m_viewSize || size.isEmpty())
        return;
    m_viewSize = size;
    Q_EMIT layoutChanged();
    refreshClock();
}

void ViewBridge::setRunning(bool running)
{
    if (running == m_running)
        return;
    m_running = running;
    if (running) {
        refreshClock();
        armClockTimer();
    } else {
        m_clockTimer.stop();
    }
    updateSong();
    Q_EMIT runningChanged();
}

void ViewBridge::showPicture(const QString &file, const MediaItem &item)
{
    const MotionPath path = planMotion(item.size, m_viewSize, item.faces,
        parseStyle(m_settings.style()), parseMotion(m_settings.motion()), m_random);
    m_item = item;
    m_source = QUrl::fromLocalFile(file);
    m_from = itemTransform(path.from, item.size, m_viewSize);
    m_to = itemTransform(path.to, item.size, m_viewSize);
    m_hasPicture = true;
    m_video = item.kind == QLatin1String("video");
    ++m_slide;
    Q_EMIT slideChanged();
}

void ViewBridge::showFallback()
{
    m_item = { };
    m_source.clear();
    m_hasPicture = false;
    m_video = false;
    ++m_slide;
    Q_EMIT slideChanged();
}

void ViewBridge::refreshClock()
{
    const QDateTime now = m_clock.now();
    const ClockText text = clockAndDateText(now, QLocale::system());
    const QPointF drift = driftOffset(now.toSecsSinceEpoch(), m_viewSize.height() / 100.0);
    if (text.time == m_clockText && text.date == m_dateText && drift == m_drift)
        return;
    m_clockText = text.time;
    m_dateText = text.date;
    m_drift = drift;
    Q_EMIT clockChanged();
}

void ViewBridge::reportPictureFailed()
{
    Q_EMIT pictureFailed();
}

void ViewBridge::reportVideoUnavailable()
{
    if (m_videoUnavailable)
        return;
    m_videoUnavailable = true;
    qCWarning(lcBridge) << "Qt Multimedia is not available; videos are skipped";
    Q_EMIT videoUnavailable();
}

void ViewBridge::armClockTimer()
{
    const QTime time = m_clock.now().time();
    m_clockTimer.start(60000 - (time.second() * 1000 + time.msec()) + 50);
}

} // namespace ambient
