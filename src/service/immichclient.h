// The user's Immich server: version detection, the random search in the shape the server
// understands, albums and people for the settings window, face boxes, and downloads. The API key
// goes only into the x-api-key header; it is never logged.
#pragma once

#include "immich.h"
#include "random.h"

#include <QObject>
#include <QUrl>

#include <functional>
#include <optional>

namespace ambient {

class HttpClient;
struct HttpReply;
struct HttpRequest;

enum class ImmichResult {
    Ok,
    NotConfigured,
    Unreachable, // no answer, a timeout, or not an Immich server
    Unauthorized, // 401: the key is wrong or revoked
    Forbidden, // 403: the key lacks a permission
    Failed, // any other answer
};

QString immichResultName(ImmichResult result);

class ImmichClient : public QObject {
    Q_OBJECT
public:
    ImmichClient(HttpClient &http, Random random, QObject *parent = nullptr);

    // A new server or key; the version is detected again. An empty URL or key: not configured.
    void setServer(const QUrl &base, const QString &apiKey);
    bool configured() const;
    // Whether the last search, album or people request succeeded.
    bool connected() const { return m_connected; }
    std::optional<SearchShape> shape() const { return m_shape; }
    void setTimeoutMs(int milliseconds) { m_timeoutMs = milliseconds; }

    // About `size` random assets that match the filters.
    void search(const ImmichFilters &filters, int size,
        std::function<void(ImmichResult, const QList<MediaItem> &)> done);
    void albums(std::function<void(ImmichResult, const QList<NamedId> &)> done);
    // Every tag, by its full path.
    void tags(std::function<void(ImmichResult, const QList<NamedId> &)> done);
    // Every page of named, visible people.
    void people(std::function<void(ImmichResult, const QList<NamedId> &)> done);
    // Face boxes of an asset; empty when unknown. A key without face.read is not asked again.
    void faces(const QString &assetId, std::function<void(const QList<QRectF> &)> done);
    // A photo or the playback of a video, written to `file`. A photo comes in full size when `full`
    // (the original for JPEG, PNG and other formats a browser shows, Immich's full-size copy for
    // the others when the server makes them, else its preview), or as Immich's preview (1440 pixels
    // on the long side unless the server is set otherwise). When the full size cannot be had (too
    // large, or the key may not download originals) the preview is fetched instead.
    void download(const MediaItem &item, const QString &file, std::function<void(bool ok)> done,
        bool full = false);

Q_SIGNALS:
    void connectedChanged(bool connected);

private:
    using Reply = std::function<void(ImmichResult, const HttpReply &)>;
    HttpRequest request(const QString &path, const QByteArray &body = { }) const;
    void send(const HttpRequest &request, Reply done);
    void withShape(std::function<void(ImmichResult)> next);
    void list(const QString &path, QList<NamedId> (*parse)(const QJsonArray &),
        std::function<void(ImmichResult, const QList<NamedId> &)> done);
    void peoplePage(int page, QList<NamedId> found,
        std::function<void(ImmichResult, const QList<NamedId> &)> done);
    void setConnected(bool connected);

    HttpClient &m_http;
    Random m_random;
    QUrl m_base;
    QString m_key;
    std::optional<SearchShape> m_shape;
    bool m_connected = false;
    bool m_facesAllowed = true;
    int m_timeoutMs = 15000;
    int m_generation = 0; // bumped by setServer; answers for an older server are failures
    bool m_answerIsCurrent = true;
};

} // namespace ambient
