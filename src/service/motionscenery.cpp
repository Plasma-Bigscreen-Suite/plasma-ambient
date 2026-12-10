#include "motionscenery.h"

#include "controller.h"
#include "offlinestore.h"
#include "streamrelay.h"
#include "viewbridge.h"

#include <QFile>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcScenery, "ambient.scenery")

namespace ambient {

using namespace Qt::StringLiterals;

namespace {

constexpr int kCheckMs = 1000;

// What decides whether footage shows: a change here starts over.
QString choice(const Settings &settings)
{
    return settings.scenery() + u'/' + settings.scene() + u'/'
        + (parseMotion(settings.motion()) == Motion::None ? u"still"_s : u"moving"_s);
}

} // namespace

Catalogue loadCatalogue(const QStringList &origins)
{
    QString path = u":/scenery/scenery.json"_s;
#ifdef AMBIENT_TEST_HOOKS
    if (qEnvironmentVariableIsSet("PLASMA_AMBIENT_SCENERY"))
        path = qEnvironmentVariable("PLASMA_AMBIENT_SCENERY");
#endif
    QFile file(path);
    QString problem = u"it cannot be read"_s;
    const std::optional<Catalogue> catalogue = file.open(QIODevice::ReadOnly)
        ? parseCatalogue(file.readAll(), origins, &problem)
        : std::nullopt;
    if (!catalogue) {
        qCWarning(lcScenery).noquote() << "the scenery catalogue is not usable:" << problem;
        return { };
    }
    return *catalogue;
}

MotionScenery::MotionScenery(const Catalogue &catalogue, StreamRelay &relay, OfflineStore &offline,
    ViewBridge &bridge, Controller &controller, const Clock &clock, QObject *parent)
    : QObject(parent), m_catalogue(catalogue), m_relay(relay), m_offline(offline), m_bridge(bridge),
      m_controller(controller), m_clock(clock)
{
    m_checkTimer.setInterval(kCheckMs);
    connect(&m_checkTimer, &QTimer::timeout, this, &MotionScenery::check);
    connect(
        &m_bridge, &ViewBridge::sceneFrame, this, [this] { m_watch.frame(m_clock.monotonicMs()); });
    connect(&m_bridge, &ViewBridge::sceneFailed, this, [this] {
        m_watch.fail(MotionFailure::Error);
        check();
    });
    connect(&m_relay, &StreamRelay::failed, this, [this](const QUrl &local) {
        if (local != m_local)
            return;
        m_watch.fail(MotionFailure::Network);
        check();
    });
    connect(&m_offline, &OfflineStore::changed, this, &MotionScenery::publish);
}

void MotionScenery::setSettings(const Settings &settings)
{
    const bool changed = choice(settings) != choice(m_settings);
    m_settings = settings;
    if (changed) {
        m_guard.reset();
        if (m_active && available()) {
            if (m_photos) {
                m_photos = false;
                Q_EMIT photosWanted(false);
            }
            stop();
            play();
        } else if (m_active && !m_photos) {
            stop();
            m_photos = true;
            Q_EMIT photosWanted(true);
        }
    }
    publish();
}

void MotionScenery::setScreenPixels(QSize pixels)
{
    m_screen = pixels;
}

void MotionScenery::setActive(bool active)
{
    if (active == m_active)
        return;
    m_active = active;
    stop();
    m_photos = true;
    if (active && available()) {
        m_photos = false;
        play();
    }
    publish();
}

const Scene *MotionScenery::scene() const
{
    const Scene *chosen = m_catalogue.find(m_settings.scene());
    if (chosen)
        return chosen;
    return m_catalogue.scenes.isEmpty() ? nullptr : &m_catalogue.scenes.first();
}

std::optional<Rendition> MotionScenery::rendition(const Scene &scene) const
{
    const int cap = m_guard.maxHeight();
    if (m_offline.contains(scene.id)) {
        const OfflineEntry entry = m_offline.entry(scene.id);
        for (const Rendition &copy : scene.renditions) {
            if (copy.url == entry.url && (cap == 0 || copy.size.height() <= cap))
                return copy;
        }
    }
    return chooseRendition(scene, m_screen, cap);
}

bool MotionScenery::available() const
{
    const Scene *chosen = scene();
    return m_settings.scenery() == "motion"_L1 && parseMotion(m_settings.motion()) != Motion::None
        && chosen && rendition(*chosen) && m_guard.mayTry(m_clock.monotonicMs());
}

QUrl MotionScenery::source() const
{
    return m_local;
}

FootageStatus MotionScenery::status() const
{
    const Scene *chosen = scene();
    return { available(), chosen ? chosen->id : QString(), m_offline.scenes() };
}

void MotionScenery::publish()
{
    m_controller.setFootage(status());
}

void MotionScenery::play()
{
    const Scene &chosen = *scene();
    const Rendition copy = *rendition(chosen);
    const bool local = m_offline.contains(chosen.id) && m_offline.entry(chosen.id).url == copy.url;
    m_height = copy.size.height();
    m_streamed = !local;
    m_local = local ? QUrl::fromLocalFile(m_offline.filePath(chosen.id))
                    : m_relay.open(copy.url, copy.bytes);
    m_watch = PlaybackWatch(m_clock.monotonicMs(), chosen.fps);
    if (m_local.isEmpty()) {
        m_streamed = false;
        failed(MotionFailure::Network);
        return;
    }
    qCInfo(lcScenery).noquote() << "playing" << chosen.id << "at" << copy.size.height() << "lines,"
                                << copy.codec << (local ? "from its offline copy" : "streamed");
    MediaItem item;
    item.key = u"scene-"_s + chosen.id;
    item.sourceId = chosen.id;
    item.kind = u"video"_s;
    item.url = copy.url;
    item.sourceUrl = chosen.sourceUrl;
    item.title = chosen.title;
    item.region = chosen.place;
    item.attribution = chosen.attribution();
    item.size = copy.size;
    item.measured = true;
    m_bridge.showScene(m_local, item);
    m_controller.setCurrent(item);
    m_checkTimer.start();
}

void MotionScenery::stop()
{
    if (m_streamed)
        m_relay.close(m_local);
    m_streamed = false;
    m_local.clear();
}

// Every second while footage plays, and while it waits after a failure.
void MotionScenery::check()
{
    if (!playing()) {
        if (!m_guard.mayTry(m_clock.monotonicMs()))
            return;
        // The wait is over: footage again, if a session runs.
        m_checkTimer.stop();
        if (m_active && m_photos && available()) {
            qCInfo(lcScenery) << "trying motion scenery again";
            m_photos = false;
            Q_EMIT photosWanted(false);
            play();
        }
        publish();
        return;
    }
    const MotionFailure failure = m_watch.check(m_clock.monotonicMs());
    if (failure != MotionFailure::None) {
        failed(failure);
        return;
    }
    // A smooth window: the waits after failures start over.
    if (m_watch.proven())
        m_guard.proven();
}

void MotionScenery::failed(MotionFailure failure)
{
    const int height = m_height;
    stop();
    const Scene &chosen = *scene();
    const bool smaller = height > 1 && chooseRendition(chosen, m_screen, height - 1).has_value();
    const MotionGuard::Next next = m_guard.failed(failure, height, smaller, m_clock.monotonicMs());
    qCInfo(lcScenery).noquote() << "motion scenery:" << failureName(failure) << "at" << height
                                << "lines;"
                                << (next == MotionGuard::Next::SmallerCopy
                                           ? u"trying a smaller copy"_s
                                           : u"showing the photos for now"_s);
    if (next == MotionGuard::Next::SmallerCopy) {
        play();
        return;
    }
    m_photos = true;
    Q_EMIT photosWanted(true);
    m_checkTimer.start();
    publish();
}

} // namespace ambient
