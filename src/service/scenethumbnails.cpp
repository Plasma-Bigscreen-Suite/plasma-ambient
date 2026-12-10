#include "scenethumbnails.h"

#include "httpclient.h"

#include <QMutexLocker>

namespace ambient {

using namespace Qt::StringLiterals;

namespace {

// Answers image://scenery/<id>: the thumbnail, or a dark tile while there is none.
class ThumbnailImages : public QQuickImageProvider {
public:
    using Lookup = std::function<QImage(const QString &)>;

    explicit ThumbnailImages(Lookup lookup)
        : QQuickImageProvider(QQuickImageProvider::Image), m_lookup(std::move(lookup))
    {
    }

    QImage requestImage(const QString &id, QSize *size, const QSize &) override
    {
        QImage image = m_lookup(id.section(u'?', 0, 0));
        if (image.isNull()) {
            image = QImage(16, 9, QImage::Format_RGB32);
            image.fill(QColor(0x2a, 0x33, 0x46));
        }
        *size = image.size();
        return image;
    }

private:
    Lookup m_lookup;
};

} // namespace

SceneThumbnails::SceneThumbnails(HttpClient &http, const Catalogue &catalogue, QObject *parent)
    : QObject(parent), m_http(http), m_catalogue(catalogue), m_store(std::make_shared<Store>())
{
}

void SceneThumbnails::fetch()
{
    if (m_busy)
        return;
    m_tried.clear();
    next();
}

void SceneThumbnails::next()
{
    for (const Scene &scene : m_catalogue.scenes) {
        if (has(scene.id) || m_tried.contains(scene.id))
            continue;
        m_busy = true;
        HttpRequest request(scene.thumbnail);
        request.maxBytes = kMaxThumbnailBytes;
        const QString id = scene.id;
        m_http.send(request, this, [this, id](const HttpReply &reply) {
            const QImage image = reply.kind == HttpReply::Ok
                ? QImage::fromData(reply.body).convertToFormat(QImage::Format_RGB32)
                : QImage();
            m_busy = false;
            m_tried.insert(id); // a failed one is asked again when the browser opens again
            if (!image.isNull()) {
                QMutexLocker lock(&m_store->mutex);
                m_store->images.insert(id, image);
                lock.unlock();
                Q_EMIT ready(id);
            }
            next();
        });
        return;
    }
}

bool SceneThumbnails::has(const QString &scene) const
{
    const QMutexLocker lock(&m_store->mutex);
    return m_store->images.contains(scene);
}

QImage SceneThumbnails::image(const QString &scene) const
{
    const QMutexLocker lock(&m_store->mutex);
    return m_store->images.value(scene);
}

qint64 SceneThumbnails::bytes() const
{
    const QMutexLocker lock(&m_store->mutex);
    qint64 total = 0;
    for (const QImage &image : std::as_const(m_store->images))
        total += image.sizeInBytes();
    return total;
}

QQuickImageProvider *SceneThumbnails::provider() const
{
    const std::shared_ptr<Store> store = m_store;
    return new ThumbnailImages([store](const QString &id) {
        const QMutexLocker lock(&store->mutex);
        return store->images.value(id);
    });
}

} // namespace ambient
