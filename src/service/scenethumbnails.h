// The thumbnails of the motion scenery browser: fetched from the catalogue's thumbnail URLs (small
// JPEGs at a standard Commons size), one at a time, when the browser opens, and kept in memory
// only, for as long as the service runs. Nothing is written to disk. The settings window shows
// them as image://scenery/<scene id>.
#pragma once

#include "scenery.h"

#include <QHash>
#include <QImage>
#include <QMutex>
#include <QObject>
#include <QQuickImageProvider>
#include <QSet>

#include <memory>

namespace ambient {

class HttpClient;

// The largest thumbnail file taken.
inline constexpr qint64 kMaxThumbnailBytes = 512 * 1024;

class SceneThumbnails : public QObject {
    Q_OBJECT
public:
    SceneThumbnails(HttpClient &http, const Catalogue &catalogue, QObject *parent = nullptr);

    // Fetches the thumbnails not here yet, one after the other; a failed one is asked again the
    // next time.
    void fetch();
    bool has(const QString &scene) const;
    QImage image(const QString &scene) const;
    // The bytes the decoded images take in memory.
    qint64 bytes() const;
    bool busy() const { return m_busy; }

    // A provider for a QML engine (which owns it); it reads the images held here.
    QQuickImageProvider *provider() const;

Q_SIGNALS:
    void ready(const QString &scene);

private:
    struct Store {
        mutable QMutex mutex;
        QHash<QString, QImage> images;
    };
    void next();

    HttpClient &m_http;
    const Catalogue &m_catalogue;
    std::shared_ptr<Store> m_store;
    bool m_busy = false;
    QSet<QString> m_tried; // since the browser opened
};

} // namespace ambient
