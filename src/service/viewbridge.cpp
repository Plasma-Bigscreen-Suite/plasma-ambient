#include "viewbridge.h"

#include "drift.h"
#include "viewmodel.h"

#include <QImage>
#include <QImageReader>
#include <QLocale>
#include <QLoggingCategory>

#include <algorithm>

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

// The picture's luma on a grid of at most 48 cells a side, decoded at that size (JPEG decodes it
// directly); empty when the file cannot be read.
LumaGrid lumaGrid(const QString &file)
{
    QImageReader reader(file);
    reader.setAutoTransform(true); // as the view shows it
    const QSize size = reader.size();
    if (size.isEmpty())
        return { };
    constexpr int cells = 48;
    const double scale = double(cells) / std::max(size.width(), size.height());
    reader.setScaledSize(
        QSize(std::max(1, int(size.width() * scale)), std::max(1, int(size.height() * scale))));
    // A picture that does not decode gives a null image, and so an empty grid.
    const QImage image = reader.read().convertToFormat(QImage::Format_Grayscale8);
    LumaGrid grid;
    grid.width = image.width();
    grid.height = image.height();
    for (int y = 0; y < image.height(); ++y) {
        const uchar *line = image.constScanLine(y);
        for (int x = 0; x < image.width(); ++x)
            grid.values.append(line[x] / 255.0);
    }
    return grid;
}

// The fallback's gradient: dark everywhere.
const LumaGrid kFallbackGrid { 1, 1, { 0.25 } };

int textAlignment(double alignX)
{
    if (alignX < 0.25)
        return Qt::AlignLeft;
    return alignX > 0.75 ? Qt::AlignRight : Qt::AlignHCenter;
}

QColor colour(Rgb rgb, double alpha = 1.0)
{
    return QColor::fromRgbF(float(rgb.r), float(rgb.g), float(rgb.b), float(alpha));
}

} // namespace

ViewBridge::ViewBridge(const Clock &clock, Random random, QObject *parent)
    : QObject(parent), m_clock(clock), m_random(std::move(random))
{
    m_overlay.configure(overlayParams(m_settings), m_clock.monotonicMs());
    m_clockTimer.setSingleShot(true);
    connect(&m_clockTimer, &QTimer::timeout, this, [this] {
        refreshClock();
        armClockTimer();
    });
    refreshClock();
    m_songTimer.setInterval(1000);
    connect(&m_songTimer, &QTimer::timeout, this, &ViewBridge::refreshSong);
    m_overlayTimer.setSingleShot(true);
    connect(&m_overlayTimer, &QTimer::timeout, this, &ViewBridge::refreshOverlay);
    planPan();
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

QSizeF ViewBridge::pictureSize() const
{
    return m_pictureSize;
}

int ViewBridge::moveDuration() const
{
    return m_moveDuration;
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

double ViewBridge::driftFromX() const
{
    return m_driftFrom.x();
}

double ViewBridge::driftFromY() const
{
    return m_driftFrom.y();
}

double ViewBridge::driftToX() const
{
    return m_driftTo.x();
}

double ViewBridge::driftToY() const
{
    return m_driftTo.y();
}

int ViewBridge::driftDuration() const
{
    return m_driftDuration;
}

double ViewBridge::clockAlignX() const
{
    return anchorAlignment(m_overlay.anchor()).x();
}

double ViewBridge::clockAlignY() const
{
    return anchorAlignment(m_overlay.anchor()).y();
}

int ViewBridge::clockTextAlign() const
{
    return textAlignment(clockAlignX());
}

double ViewBridge::creditsAlignX() const
{
    return anchorAlignment(creditsAnchor(m_overlay.anchor())).x();
}

double ViewBridge::creditsAlignY() const
{
    return anchorAlignment(creditsAnchor(m_overlay.anchor())).y();
}

int ViewBridge::creditsTextAlign() const
{
    return textAlignment(creditsAlignX());
}

double ViewBridge::insetX() const
{
    return marginX() + driftAmplitude();
}

double ViewBridge::insetY() const
{
    return marginY() + driftAmplitude();
}

bool ViewBridge::overlayShown() const
{
    return m_overlay.shown();
}

int ViewBridge::overlayFade() const
{
    return int(m_overlay.params().fadeMs);
}

QColor ViewBridge::textColor() const
{
    return colour(m_overlay.tint());
}

QColor ViewBridge::clockScrim() const
{
    return colour({ 0, 0, 0 }, m_overlay.clockScrim());
}

QColor ViewBridge::creditsScrim() const
{
    return colour({ 0, 0, 0 }, m_overlay.creditsScrim());
}

double ViewBridge::driftAmplitude() const
{
    return m_overlay.params().driftAmplitude * unit();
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

QVariantMap ViewBridge::pan() const
{
    return { { QStringLiteral("x"), m_pan.fromX }, { QStringLiteral("y"), m_pan.y },
        { QStringLiteral("width"), m_pan.width }, { QStringLiteral("height"), m_pan.height },
        { QStringLiteral("toX"), m_pan.toX }, { QStringLiteral("sweepMs"), m_pan.sweepMs } };
}

// Footage covers the view and may pan; any other video fills it.
void ViewBridge::planPan()
{
    const ScenePan pan = m_scene ? planScenePan(m_item.size, m_viewSize,
                                       QSize(int(m_viewSize.width() * m_devicePixelRatio),
                                           int(m_viewSize.height() * m_devicePixelRatio)),
                                       parseMotion(m_settings.motion()))
                                 : planScenePan({ }, m_viewSize, { }, Motion::None);
    if (pan.width == m_pan.width && pan.height == m_pan.height && pan.fromX == m_pan.fromX
        && pan.toX == m_pan.toX && pan.y == m_pan.y && pan.sweepMs == m_pan.sweepMs)
        return;
    m_pan = pan;
    Q_EMIT panChanged();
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

bool ViewBridge::overlayTimerActive() const
{
    return m_overlayTimer.isActive();
}

const OverlayPlan &ViewBridge::overlay() const
{
    return m_overlay;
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
    m_overlay.configure(overlayParams(settings), m_clock.monotonicMs());
    Q_EMIT settingsChanged();
    Q_EMIT layoutChanged();
    overlayUpdated();
    refreshClock();
    updateSong();
    planPan();
}

void ViewBridge::setViewSize(QSizeF size, double devicePixelRatio)
{
    if ((size == m_viewSize && devicePixelRatio == m_devicePixelRatio) || size.isEmpty())
        return;
    m_viewSize = size;
    m_devicePixelRatio = devicePixelRatio;
    Q_EMIT layoutChanged();
    Q_EMIT overlayChanged();
    refreshClock();
    planPan();
    if (!m_hasPicture || m_video)
        return;
    // The rest of the move, planned again for the new shape (a crop of the old shape would not
    // cover it), from as far along as the move has got.
    m_path = planMotion(m_item.size, m_viewSize, m_item.faces, parseStyle(m_settings.style()),
        parseMotion(m_settings.motion()), m_random, duration() / 1000.0);
    const double elapsed = double(m_clock.monotonicMs() - m_slideStartMs);
    planTransforms(std::clamp(elapsed / duration(), 0.0, 1.0));
    Q_EMIT moveChanged();
}

void ViewBridge::planTransforms(double progress)
{
    m_from = itemTransform(cropAt(m_path, progress), m_item.size, m_viewSize);
    m_to = itemTransform(m_path.to, m_item.size, m_viewSize);
    m_moveDuration = int(std::lround(duration() * (1 - progress)));
    m_pictureSize = decodeSize(m_from, m_to, m_item.size, m_devicePixelRatio);
}

void ViewBridge::setRunning(bool running)
{
    if (running == m_running)
        return;
    m_running = running;
    if (running) {
        refreshClock();
        armClockTimer();
        refreshOverlay();
    } else {
        m_clockTimer.stop();
        m_overlayTimer.stop();
    }
    updateSong();
    Q_EMIT runningChanged();
}

void ViewBridge::showPicture(const QString &file, const MediaItem &item)
{
    const MotionPath path
        = planMotion(item.size, m_viewSize, item.faces, parseStyle(m_settings.style()),
            parseMotion(m_settings.motion()), m_random, duration() / 1000.0);
    m_item = item;
    m_source = QUrl::fromLocalFile(file);
    m_path = path;
    m_slideStartMs = m_clock.monotonicMs();
    planTransforms(0);
    m_hasPicture = true;
    m_video = item.kind == QLatin1String("video");
    m_scene = false;
    planPan();
    ++m_slide;
    m_overlay.setBackdrop(m_video ? LumaGrid { } : lumaGrid(file), { path.from, path.to });
    Q_EMIT slideChanged();
    m_overlay.relocate(m_clock.monotonicMs());
    overlayUpdated();
}

void ViewBridge::showFallback()
{
    m_item = { };
    m_source.clear();
    m_hasPicture = false;
    m_video = false;
    m_scene = false;
    ++m_slide;
    m_overlay.setBackdrop(kFallbackGrid, { });
    Q_EMIT slideChanged();
    m_overlay.relocate(m_clock.monotonicMs());
    overlayUpdated();
}

void ViewBridge::showScene(const QUrl &source, const MediaItem &item)
{
    m_item = item;
    m_source = source;
    m_hasPicture = true;
    m_video = true;
    m_scene = true;
    planPan();
    ++m_slide;
    m_overlay.setBackdrop(LumaGrid { }, { });
    Q_EMIT slideChanged();
    m_overlay.relocate(m_clock.monotonicMs());
    overlayUpdated();
}

void ViewBridge::refreshClock()
{
    const QDateTime now = m_clock.now();
    const ClockText text = clockAndDateText(now, QLocale::system());
    if (text.time != m_clockText || text.date != m_dateText) {
        m_clockText = text.time;
        m_dateText = text.date;
        Q_EMIT clockChanged();
    }
    // This minute's stretch of the drift, from where it is now to where it is at the next minute.
    const qint64 nowMs = now.toMSecsSinceEpoch();
    const qint64 nextMs = (nowMs / 60000 + 1) * 60000;
    const double amplitude = driftAmplitude();
    const QPointF from = driftOffset(nowMs / 1000, amplitude);
    const QPointF to = driftOffset(nextMs / 1000, amplitude);
    if (from == m_driftFrom && to == m_driftTo)
        return;
    m_driftFrom = from;
    m_driftTo = to;
    m_driftDuration = int(nextMs - nowMs);
    Q_EMIT driftChanged();
}

void ViewBridge::refreshOverlay()
{
    m_overlay.tick(m_clock.monotonicMs());
    overlayUpdated();
}

void ViewBridge::overlayUpdated()
{
    Q_EMIT overlayChanged();
    armOverlayTimer();
}

void ViewBridge::armOverlayTimer()
{
    if (!m_running)
        return;
    m_overlayTimer.start(
        int(std::clamp<qint64>(m_overlay.nextDeadlineMs() - m_clock.monotonicMs(), 0, 3600000)));
}

void ViewBridge::reportPictureFailed()
{
    if (m_scene)
        Q_EMIT sceneFailed();
    else
        Q_EMIT pictureFailed();
}

void ViewBridge::reportVideoFrame()
{
    if (m_scene)
        Q_EMIT sceneFrame();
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
