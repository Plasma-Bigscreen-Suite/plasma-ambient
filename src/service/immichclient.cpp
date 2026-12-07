#include "immichclient.h"

#include "httpclient.h"
#include "scenicclient.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QUrlQuery>

#include <memory>

Q_LOGGING_CATEGORY(lcImmich, "ambient.immich")

namespace ambient {

namespace {

ImmichResult resultOf(const HttpReply &reply)
{
    if (reply.kind == HttpReply::Ok)
        return ImmichResult::Ok;
    if (reply.kind != HttpReply::Http)
        return ImmichResult::Unreachable;
    if (reply.status == 401)
        return ImmichResult::Unauthorized;
    if (reply.status == 403)
        return ImmichResult::Forbidden;
    return ImmichResult::Failed;
}

constexpr int kPeoplePageSize = 500;
constexpr int kMaxPeoplePages = 20;

} // namespace

QString immichResultName(ImmichResult result)
{
    static const char *const names[] = {
        "ok",
        "not configured",
        "unreachable",
        "unauthorized",
        "forbidden",
        "failed",
    };
    return QString::fromLatin1(names[static_cast<int>(result)]);
}

ImmichClient::ImmichClient(HttpClient &http, Random random, QObject *parent)
    : QObject(parent), m_http(http), m_random(std::move(random))
{
}

void ImmichClient::setServer(const QUrl &base, const QString &apiKey)
{
    ++m_generation;
    m_base = base;
    m_key = apiKey;
    m_shape.reset();
    m_facesAllowed = true;
    setConnected(false);
}

bool ImmichClient::configured() const
{
    return m_base.isValid() && !m_base.isEmpty() && !m_key.isEmpty();
}

void ImmichClient::setConnected(bool connected)
{
    // An answer for an older server says nothing about the current one.
    if (!m_answerIsCurrent || connected == m_connected)
        return;
    m_connected = connected;
    qCInfo(lcImmich) << (connected ? "connected" : "not connected");
    Q_EMIT connectedChanged(connected);
}

HttpRequest ImmichClient::request(const QString &path, const QByteArray &body) const
{
    HttpRequest request(immichUrl(m_base, path), body);
    request.headers.append(qMakePair(QByteArray("x-api-key"), m_key.toUtf8()));
    request.timeoutMs = m_timeoutMs;
    return request;
}

void ImmichClient::send(const HttpRequest &request, Reply done)
{
    const int generation = m_generation;
    m_http.send(request, this, [this, generation, done](const HttpReply &reply) {
        // An answer for a server that is no longer configured counts as a failure.
        m_answerIsCurrent = generation == m_generation;
        done(m_answerIsCurrent ? resultOf(reply) : ImmichResult::Failed, reply);
        m_answerIsCurrent = true;
    });
}

void ImmichClient::withShape(std::function<void(ImmichResult)> next)
{
    if (!configured()) {
        next(ImmichResult::NotConfigured);
        return;
    }
    if (m_shape) {
        next(ImmichResult::Ok);
        return;
    }
    // The version needs no key: what it says decides the shape of every search.
    HttpRequest version(immichUrl(m_base, QStringLiteral("/api/server/version")));
    version.timeoutMs = m_timeoutMs;
    send(version, [this, next](ImmichResult result, const HttpReply &reply) {
        const std::optional<ServerVersion> parsed = result == ImmichResult::Ok
            ? parseServerVersion(QJsonDocument::fromJson(reply.body).object())
            : std::nullopt;
        if (!parsed) {
            qCWarning(lcImmich).noquote()
                << "the server's version cannot be read:" << immichResultName(result);
            setConnected(false);
            next(ImmichResult::Unreachable);
            return;
        }
        m_shape = shapeFor(*parsed);
        qCInfo(lcImmich).nospace()
            << "server " << parsed->major << '.' << parsed->minor << '.' << parsed->patch << ", "
            << (*m_shape == SearchShape::Filter ? "filter" : "flat") << " search";
        next(ImmichResult::Ok);
    });
}

void ImmichClient::search(const ImmichFilters &filters, int size,
    std::function<void(ImmichResult, const QList<MediaItem> &)> done)
{
    withShape([this, filters, size, done](ImmichResult ready) {
        if (ready != ImmichResult::Ok) {
            done(ready, { });
            return;
        }
        if (filters.matchesNothing) {
            done(ImmichResult::Ok, { });
            return;
        }
        const QList<QJsonObject> bodies = randomSearchBodies(filters, *m_shape, size, m_random);
        struct Gather {
            qsizetype left = 0;
            ImmichResult result = ImmichResult::Ok;
            QList<QList<MediaItem>> results;
        };
        auto gather = std::make_shared<Gather>();
        gather->left = bodies.size();
        for (const QJsonObject &body : bodies) {
            send(request(QStringLiteral("/api/search/random"),
                     QJsonDocument(body).toJson(QJsonDocument::Compact)),
                [this, gather, filters, done](ImmichResult result, const HttpReply &reply) {
                    const QJsonDocument document = QJsonDocument::fromJson(reply.body);
                    if (result == ImmichResult::Ok && !document.isArray())
                        result = ImmichResult::Failed;
                    if (result == ImmichResult::Ok)
                        gather->results.append(parseSearch(document, filters.media));
                    else if (gather->result == ImmichResult::Ok)
                        gather->result = result;
                    if (--gather->left > 0)
                        return;
                    if (gather->result != ImmichResult::Ok) {
                        qCWarning(lcImmich).noquote()
                            << "search failed:" << immichResultName(gather->result);
                        // The server may have changed (an upgrade): read its version again.
                        m_shape.reset();
                    }
                    setConnected(gather->result == ImmichResult::Ok);
                    done(gather->result,
                        gather->result == ImmichResult::Ok ? mergeAssets(gather->results)
                                                           : QList<MediaItem> { });
                });
        }
    });
}

void ImmichClient::albums(std::function<void(ImmichResult, const QList<NamedId> &)> done)
{
    list(QStringLiteral("/api/albums"), parseAlbums, std::move(done));
}

void ImmichClient::tags(std::function<void(ImmichResult, const QList<NamedId> &)> done)
{
    list(QStringLiteral("/api/tags"), parseTags, std::move(done));
}

void ImmichClient::list(const QString &path, QList<NamedId> (*parse)(const QJsonArray &),
    std::function<void(ImmichResult, const QList<NamedId> &)> done)
{
    if (!configured()) {
        done(ImmichResult::NotConfigured, { });
        return;
    }
    send(request(path), [this, parse, done](ImmichResult result, const HttpReply &reply) {
        const QJsonDocument document = QJsonDocument::fromJson(reply.body);
        if (result == ImmichResult::Ok && !document.isArray())
            result = ImmichResult::Failed;
        setConnected(result == ImmichResult::Ok);
        done(result, result == ImmichResult::Ok ? parse(document.array()) : QList<NamedId> { });
    });
}

void ImmichClient::people(std::function<void(ImmichResult, const QList<NamedId> &)> done)
{
    if (!configured()) {
        done(ImmichResult::NotConfigured, { });
        return;
    }
    peoplePage(1, { }, std::move(done));
}

void ImmichClient::peoplePage(
    int page, QList<NamedId> found, std::function<void(ImmichResult, const QList<NamedId> &)> done)
{
    HttpRequest call = request(QStringLiteral("/api/people"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("page"), QString::number(page));
    query.addQueryItem(QStringLiteral("size"), QString::number(kPeoplePageSize));
    query.addQueryItem(QStringLiteral("withHidden"), QStringLiteral("false"));
    call.url.setQuery(query);
    send(call, [this, page, found, done](ImmichResult result, const HttpReply &reply) mutable {
        const QJsonDocument document = QJsonDocument::fromJson(reply.body);
        if (result == ImmichResult::Ok && !document.isObject())
            result = ImmichResult::Failed;
        if (result != ImmichResult::Ok) {
            setConnected(false);
            done(result, { });
            return;
        }
        const PeoplePage parsed = parsePeople(document.object());
        found.append(parsed.people);
        if (parsed.hasNextPage && page < kMaxPeoplePages) {
            peoplePage(page + 1, found, done);
            return;
        }
        setConnected(true);
        done(ImmichResult::Ok, found);
    });
}

void ImmichClient::faces(const QString &assetId, std::function<void(const QList<QRectF> &)> done)
{
    if (!configured() || !m_facesAllowed || !isImmichId(assetId)) {
        done({ });
        return;
    }
    HttpRequest call = request(QStringLiteral("/api/faces"));
    call.url.setQuery(QUrlQuery { { QStringLiteral("id"), assetId } });
    send(call, [this, done](ImmichResult result, const HttpReply &reply) {
        if (result == ImmichResult::Forbidden) {
            qCInfo(lcImmich) << "the key may not read faces; pictures are framed without them";
            m_facesAllowed = false;
        }
        const QJsonDocument document = QJsonDocument::fromJson(reply.body);
        done(result == ImmichResult::Ok ? parseFaces(document.array()) : QList<QRectF> { });
    });
}

void ImmichClient::download(
    const MediaItem &item, const QString &file, std::function<void(bool ok)> done, bool full)
{
    if (!configured() || !isImmichId(item.sourceId)) {
        done(false);
        return;
    }
    const bool video = item.kind == QLatin1String("video");
    HttpRequest call = request(QStringLiteral("/api/assets/%1/%2")
            .arg(item.sourceId,
                video ? QStringLiteral("video/playback") : QStringLiteral("thumbnail")));
    // Full size redirects, within the server, to the original or to the preview.
    if (!video) {
        call.url.setQuery(QUrlQuery { { QStringLiteral("size"),
            full ? QStringLiteral("fullsize") : QStringLiteral("preview") } });
    }
    call.maxBytes = video ? kMaxVideoBytes : kMaxImageBytes;
    call.timeoutMs = video ? m_timeoutMs * 8 : m_timeoutMs * 2;
    call.saveTo = file;
    send(call, [this, item, file, done, full, video](ImmichResult result, const HttpReply &) {
        if (result != ImmichResult::Ok && full && !video && m_answerIsCurrent) {
            qCInfo(lcImmich) << "the full-size photo could not be had; fetching the preview";
            download(item, file, done, false);
            return;
        }
        done(result == ImmichResult::Ok);
    });
}

} // namespace ambient
