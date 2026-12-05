#include "slideshow.h"

#include "controller.h"
#include "mediacache.h"
#include "scenicclient.h"
#include "viewbridge.h"

#include <QJsonArray>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcSlides, "ambient.slideshow")

namespace ambient {

namespace {

const auto kCollection = QStringLiteral("collection");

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

bool isScenicKey(const QString &key)
{
    return key.startsWith(QLatin1String("commons-")) || key.startsWith(QLatin1String("nasa-"));
}

} // namespace

Slideshow::Slideshow(MediaCache &cache, ScenicClient &scenic, ViewBridge &bridge,
    Controller &controller, const Clock &clock, Random random, QObject *parent)
    : QObject(parent), m_cache(cache), m_scenic(scenic), m_bridge(bridge), m_controller(controller),
      m_clock(clock), m_playlist(std::move(random))
{
    connect(&m_timer, &QTimer::timeout, this, &Slideshow::next);
    m_timer.setInterval(m_settings.interval() * 1000);
}

void Slideshow::setSettings(const Settings &settings)
{
    const bool collectionChanged = settings.collection() != m_settings.collection();
    m_settings = settings;
    m_timer.setInterval(settings.interval() * 1000);
    if (collectionChanged) {
        ++m_generation;
        m_candidates.clear();
        m_fetching = false;
        m_downloading = false;
        rebuildPlaylist();
        if (m_active)
            next();
    }
    updateTimer();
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
    for (const QString &key : m_cache.keys()) {
        if (!isScenicKey(key))
            continue;
        const QJsonObject details = m_cache.details(key);
        if (collection == QLatin1String("all") || details.value(kCollection) == collection)
            keys.append(key);
    }
    m_playlist.setItems(keys);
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

void Slideshow::refill()
{
    if (!m_active || busy() || m_clock.monotonicMs() < m_retryAt)
        return;
    if (!m_candidates.isEmpty()) {
        download();
        return;
    }
    m_fetching = true;
    const int generation = m_generation;
    m_scenic.fetch(m_settings.collection(), m_clock.now().date().month(),
        [this, generation](bool ok, const QList<MediaItem> &items) {
            if (generation != m_generation)
                return;
            m_fetching = false;
            if (!ok) {
                failed();
                return;
            }
            succeeded();
            for (const MediaItem &item : items) {
                const bool video = item.kind == QLatin1String("video");
                if (!m_cache.contains(item.key) && (m_videoSupported || !video))
                    m_candidates.append(item);
            }
            if (!m_candidates.isEmpty())
                download();
        });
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
    const QString collection = m_settings.collection();
    m_scenic.download(
        item, m_cache.filePath(item.key), [this, item, generation, collection](bool ok) {
            if (generation != m_generation)
                return;
            m_downloading = false;
            if (!ok) {
                failed();
                return;
            }
            succeeded();
            QJsonObject details = item.details();
            details.insert(kCollection, collection);
            m_cache.add(item.key, details);
            m_cache.evict(qint64(m_settings.cacheLimitMb()) << 20, { m_current });
            m_cache.save();
            rebuildPlaylist();
            if (m_active && m_showingFallback)
                next();
        });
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
