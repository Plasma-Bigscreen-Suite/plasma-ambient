// Scenic pictures from Wikimedia Commons and NASA. Each refill asks one source for one page,
// taking the collection's Commons categories and NASA queries in turn; a source that yields
// nothing usable is skipped for the rest of the session.
#pragma once

#include "endpoints.h"
#include "media.h"
#include "random.h"

#include <QHash>
#include <QObject>
#include <QSet>

#include <functional>

namespace ambient {

class HttpClient;

inline constexpr qint64 kMaxImageBytes = 40LL << 20;
inline constexpr qint64 kMaxVideoBytes = 200LL << 20;

class ScenicClient : public QObject {
    Q_OBJECT
public:
    ScenicClient(HttpClient &http, const Endpoints &endpoints, QObject *parent = nullptr);

    // One page of items for the collection in the month. ok is false when the request failed
    // (the caller backs off); an empty list with ok true means nothing new right now.
    void fetch(const QString &collection, int month,
        std::function<void(bool ok, const QList<MediaItem> &items)> done);

    // Writes the item's file. NASA items look their file up first. Only downloads from the
    // allowed origins.
    void download(const MediaItem &item, const QString &file, std::function<void(bool ok)> done);

private:
    void downloadFrom(const QUrl &url, const MediaItem &item, const QString &file,
        std::function<void(bool ok)> done);

    HttpClient &m_http;
    Endpoints m_endpoints;
    QHash<QString, QString> m_next; // per source: the continuation of the next request
    QSet<QString> m_exhausted;
    int m_turn = 0;
};

} // namespace ambient
