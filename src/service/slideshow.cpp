#include "slideshow.h"

#include "controller.h"
#include "immich.h"
#include "immichclient.h"
#include "mediacache.h"
#include "scenicclient.h"
#include "viewbridge.h"

#include <QImageReader>
#include <QJsonArray>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcSlides, "ambient.slideshow")

namespace ambient {

namespace {

const auto kCollection = QStringLiteral("collection");
const auto kFilter = QStringLiteral("filter");
const auto kImmichPrefix = QStringLiteral("immich-");
constexpr int kImmichBatch = 20;

qint64 backoffMs(int failures)
{
    switch (failures) {
    case 1:
        return 30000;
    case 2:
        return 120000;
    default:
        return 600000;
    }
}

// The size of a picture file as it shows (turned as its EXIF orientation says), from its header
// only; empty when it cannot be read.
QSize measuredSize(const QString &file)
{
    QImageReader reader(file);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    return reader.transformation().testFlag(QImageIOHandler::TransformationRotate90)
        ? size.transposed()
        : size;
}

// Immich's preview is 1440 pixels on its long side unless the server is set otherwise.
constexpr int kImmichPreviewSide = 1440;

bool isScenicKey(const QString &key)
{
    return key.startsWith(QLatin1String("commons-")) || key.startsWith(QLatin1String("nasa-"));
}

} // namespace

Slideshow::Slideshow(MediaCache &cache, ScenicClient &scenic, ImmichClient &immich,
    ViewBridge &bridge, Controller &controller, const Clock &clock, Random random, QObject *parent)
    : QObject(parent), m_cache(cache), m_scenic(scenic), m_immich(immich), m_bridge(bridge),
      m_controller(controller), m_clock(clock), m_playlist(std::move(random))
{
    connect(&m_timer, &QTimer::timeout, this, &Slideshow::next);
    m_timer.setInterval(m_settings.interval() * 1000);
}

void Slideshow::setSettings(const Settings &settings)
{
    const QByteArray identity = immichIdentity();
    const bool sourceChanged = settings.source() != m_settings.source()
        || (!immich() && settings.collection() != m_settings.collection());
    const bool filterChanged = settings.minResolution() != m_settings.minResolution()
        || settings.pictureShape() != m_settings.pictureShape();
    const bool first = !m_settingsKnown;
    m_settings = settings;
    m_settingsKnown = true;
    m_timer.setInterval(settings.interval() * 1000);
    const bool identityChanged = immichIdentity() != identity;
    if (first || identityChanged)
        purgeOtherImmichItems();
    if (sourceChanged || (immich() && identityChanged)) {
        restart();
    } else if (filterChanged) {
        // Found under the old settings: they may not show now, or a larger copy may be needed.
        m_candidates.clear();
        rebuildPlaylist();
    }
    updateTimer();
}

QSize Slideshow::screenPixels() const
{
    return m_screen;
}

void Slideshow::setScreenPixels(QSize pixels)
{
    if (pixels == m_screen)
        return;
    m_screen = pixels;
    m_candidates.clear();
    rebuildPlaylist();
}

MinResolution Slideshow::minResolution() const
{
    return parseMinResolution(m_settings.minResolution());
}

PictureFilter Slideshow::filter() const
{
    return { minResolution(), parsePictureShape(m_settings.pictureShape()), m_screen };
}

void Slideshow::setImmichServer(const QUrl &server)
{
    if (m_serverKnown && server == m_immichServer)
        return;
    m_serverKnown = true;
    m_immichServer = server;
    purgeOtherImmichItems();
    if (immich())
        restart();
}

bool Slideshow::immich() const
{
    return m_settings.source() == QLatin1String("immich");
}

QByteArray Slideshow::immichIdentity() const
{
    return filterHash(m_immichServer, filtersFrom(m_settings));
}

// Another source: what is being fetched is dropped and the new source shows.
void Slideshow::restart()
{
    ++m_generation;
    m_candidates.clear();
    m_fetching = false;
    m_downloading = false;
    m_failures = 0;
    m_retryAt = 0;
    rebuildPlaylist();
    if (m_active)
        next();
}

// Only once both the settings and the server are known: until then nothing can be judged.
void Slideshow::purgeOtherImmichItems()
{
    if (!m_settingsKnown || !m_serverKnown)
        return;
    if (m_immichServer.isEmpty()) {
        m_cache.purgePrefix(kImmichPrefix);
    } else {
        const QString identity = QString::fromLatin1(immichIdentity());
        for (const QString &key : m_cache.keys(kImmichPrefix)) {
            if (m_cache.details(key).value(kFilter).toString() != identity && key != m_current)
                m_cache.remove(key);
        }
    }
    m_cache.save();
}

void Slideshow::setActive(bool active)
{
    if (active == m_active)
        return;
    m_active = active;
    if (active) {
        rebuildPlaylist();
        next();
    } else {
        m_current.clear();
        m_showingFallback = false;
        m_cache.save();
    }
    updateTimer();
}

void Slideshow::setExposed(bool exposed)
{
    m_exposed = exposed;
    updateTimer();
}

void Slideshow::setVideoSupported(bool supported)
{
    m_videoSupported = supported;
}

void Slideshow::updateTimer()
{
    if (m_active && m_exposed)
        m_timer.start();
    else
        m_timer.stop();
}

void Slideshow::rebuildPlaylist()
{
    QStringList keys;
    const QString collection = m_settings.collection();
    const QString identity = QString::fromLatin1(immichIdentity());
    for (const QString &key : m_cache.keys()) {
        const QJsonObject details = m_cache.details(key);
        if (immich()) {
            if (key.startsWith(kImmichPrefix) && details.value(kFilter) == identity)
                keys.append(key);
        } else if (isScenicKey(key)
            && (collection == QLatin1String("all") || details.value(kCollection) == collection)) {
            keys.append(key);
        }
    }
    // Pictures cached before their size was read from the file (or by an older version) are
    // measured once; then only those min_resolution and picture_shape choose play, unless too
    // few are.
    const PictureFilter chosen = filter();
    PictureCounts counts;
    counts.total = int(keys.size());
    QStringList eligible;
    for (const QString &key : std::as_const(keys)) {
        QJsonObject details = m_cache.details(key);
        const bool video
            = details.value(QLatin1String("kind")).toString() == QLatin1String("video");
        if (!video && !details.value(QLatin1String("measured")).toBool()) {
            const QSize size = measuredSize(m_cache.filePath(key));
            details.insert(QStringLiteral("width"), size.width());
            details.insert(QStringLiteral("height"), size.height());
            details.insert(QStringLiteral("measured"), true);
            m_cache.setDetails(key, details);
        }
        const QSize size(details.value(QLatin1String("width")).toInt(),
            details.value(QLatin1String("height")).toInt());
        switch (video ? Verdict::Eligible : judge(size, chosen)) {
        case Verdict::Eligible:
            eligible.append(key);
            break;
        case Verdict::TooSmall:
            ++counts.tooSmall;
            break;
        case Verdict::NotPanorama:
            ++counts.notPanorama;
            break;
        case Verdict::UnknownSize:
            ++counts.unknownSize;
            break;
        }
    }
    counts.eligible = int(eligible.size());
    counts.showingAll = counts.eligible < kFewestToRotate && counts.eligible < counts.total;
    m_playlist.setItems(counts.showingAll ? keys : eligible);
    if (counts.showingAll) {
        qCInfo(lcSlides) << "only" << counts.eligible << "of" << counts.total
                         << "cached pictures are of the chosen quality and shape; showing all";
    }
    if (counts != m_counts) {
        m_counts = counts;
        Q_EMIT countsChanged();
    }
}

void Slideshow::next()
{
    if (!m_active)
        return;
    const QString key = m_playlist.next();
    if (key.isEmpty()) {
        m_current.clear();
        if (!m_showingFallback) {
            m_showingFallback = true;
            m_bridge.showFallback();
            m_controller.setCurrent(std::nullopt);
        }
    } else {
        show(key);
    }
    updateTimer(); // also restarts the interval after a manual `next`
    refill();
}

void Slideshow::show(const QString &key)
{
    const MediaItem item = MediaItem::fromDetails(key, m_cache.details(key));
    m_current = key;
    m_showingFallback = false;
    m_cache.touch(key);
    m_bridge.showPicture(m_cache.filePath(key), item);
    m_controller.setCurrent(item);
}

void Slideshow::pictureFailed()
{
    if (m_current.isEmpty())
        return;
    qCInfo(lcSlides) << "the view could not show an item; it leaves the cache";
    m_cache.remove(m_current);
    rebuildPlaylist();
    m_current.clear();
    next();
}

void Slideshow::clearCache()
{
    const QStringList removed = m_cache.evict(0, { m_current });
    m_cache.save();
    qCInfo(lcSlides) << "the cache was cleared," << removed.size() << "items removed";
    rebuildPlaylist();
}

void Slideshow::refill()
{
    if (!m_active || busy() || m_clock.monotonicMs() < m_retryAt)
        return;
    if (!m_candidates.isEmpty()) {
        download();
        return;
    }
    if (immich() && m_immichServer.isEmpty())
        return; // nothing to ask: the cache, then the gradient
    m_fetching = true;
    const int generation = m_generation;
    if (immich()) {
        m_immich.search(filtersFrom(m_settings), kImmichBatch,
            [this, generation](ImmichResult result, const QList<MediaItem> &items) {
                if (generation == m_generation)
                    fetched(result == ImmichResult::Ok, items);
            });
        return;
    }
    m_scenic.fetch(m_settings.collection(), m_clock.now().date().month(),
        [this, generation](bool ok, const QList<MediaItem> &items) {
            if (generation == m_generation)
                fetched(ok, items);
        });
}

void Slideshow::fetched(bool ok, const QList<MediaItem> &items)
{
    m_fetching = false;
    if (!ok) {
        failed();
        return;
    }
    succeeded();
    int left = 0;
    const PictureFilter chosen = filter();
    for (const MediaItem &item : items) {
        const bool video = item.kind == QLatin1String("video");
        if (m_cache.contains(item.key) || (!m_videoSupported && video))
            continue;
        // The copy that is good enough for min_resolution and picture_shape, if there is one.
        const std::optional<MediaItem> rendition = renditionFor(item, chosen);
        if (rendition)
            m_candidates.append(*rendition);
        else
            ++left;
    }
    if (left > 0)
        qCInfo(lcSlides) << left << "pictures found are not of the chosen quality or shape";
    if (!m_candidates.isEmpty())
        download();
}

void Slideshow::download()
{
    const MediaItem item = m_candidates.takeFirst();
    if (!m_cache.prepare()) {
        qCWarning(lcSlides) << "the cache directory cannot be created";
        failed();
        return;
    }
    m_downloading = true;
    const int generation = m_generation;
    const QString file = m_cache.filePath(item.key);
    if (item.key.startsWith(kImmichPrefix)) {
        // Faces first, so the motion can keep them in frame; a picture without them still shows.
        const QString identity = QString::fromLatin1(immichIdentity());
        m_immich.faces(
            item.sourceId, [this, item, file, generation, identity](const QList<QRectF> &faces) {
                if (generation != m_generation)
                    return;
                MediaItem withFaces = item;
                withFaces.faces = faces;
                // Immich's preview is enough only for a screen it fills and the settings "any"
                // (a panorama's preview is far less tall than the screen).
                const PictureFilter chosen = filter();
                const bool full = chosen.resolution != MinResolution::Any
                    || chosen.shape != PictureShape::Any
                    || std::max(m_screen.width(), m_screen.height()) > kImmichPreviewSide;
                m_immich.download(
                    withFaces, file,
                    [this, withFaces, generation, identity](bool ok) {
                        if (generation != m_generation)
                            return;
                        m_downloading = false;
                        if (ok)
                            store(withFaces, identity);
                        else
                            failed();
                    },
                    full);
            });
        return;
    }
    const QString collection = m_settings.collection();
    m_scenic.download(
        item, file,
        [this, item, generation, collection](bool ok) {
            if (generation != m_generation)
                return;
            m_downloading = false;
            if (ok)
                store(item, collection);
            else
                failed();
        },
        minResolution() != MinResolution::Any);
}

// `group` is the scenic collection, or the Immich identity the item was found under.
void Slideshow::store(const MediaItem &downloaded, const QString &group)
{
    succeeded();
    // What the file really is: a source may have sent a smaller copy than it said.
    MediaItem item = downloaded;
    if (item.kind != QLatin1String("video")) {
        item.size = measuredSize(m_cache.filePath(item.key));
        item.measured = true;
    }
    QJsonObject details = item.details();
    details.insert(item.key.startsWith(kImmichPrefix) ? kFilter : kCollection, group);
    m_cache.add(item.key, details);
    m_cache.evict(qint64(m_settings.cacheLimitMb()) << 20, { m_current });
    m_cache.save();
    rebuildPlaylist();
    if (m_active && m_showingFallback)
        next();
}

void Slideshow::failed()
{
    ++m_failures;
    m_retryAt = m_clock.monotonicMs() + backoffMs(m_failures);
    qCInfo(lcSlides) << "nothing new this round; trying again in" << backoffMs(m_failures) / 1000
                     << "s";
}

void Slideshow::succeeded()
{
    m_failures = 0;
    m_retryAt = 0;
}

} // namespace ambient
