#include "scenicclient.h"

#include "commands.h"
#include "httpclient.h"
#include "scenic.h"

#include <QJsonDocument>
#include <QLoggingCategory>
#include <QTimer>

Q_LOGGING_CATEGORY(lcScenic, "ambient.scenic")

namespace ambient {

namespace {

const auto kCommons = QStringLiteral("commons:");
const auto kNasa = QStringLiteral("nasa:");

QJsonObject parseObject(const QByteArray &body)
{
    return QJsonDocument::fromJson(body).object();
}

} // namespace

ScenicClient::ScenicClient(HttpClient &http, const Endpoints &endpoints, QObject *parent)
    : QObject(parent), m_http(http), m_endpoints(endpoints)
{
}

void ScenicClient::fetch(
    const QString &collection, int month, std::function<void(bool, const QList<MediaItem> &)> done)
{
    QStringList sources;
    for (const QString &category : categoriesFor(collection, month))
        sources.append(kCommons + category);
    for (const QString &query : nasaQueriesFor(collection))
        sources.append(kNasa + query);
    QString source;
    for (qsizetype i = 0; i < sources.size() && source.isEmpty(); ++i) {
        const QString candidate = sources.at((m_turn + i) % sources.size());
        if (!m_exhausted.contains(candidate))
            source = candidate;
    }
    ++m_turn;
    if (source.isEmpty()) {
        QTimer::singleShot(0, this, [done] { done(true, { }); });
        return;
    }

    const bool commons = source.startsWith(kCommons);
    const QString name = source.mid(commons ? kCommons.size() : kNasa.size());
    const QString next = m_next.value(source);
    const QUrl url = commons ? commonsQueryUrl(m_endpoints.commons, name, next)
                             : nasaSearchUrl(m_endpoints.nasa, name, QStringLiteral("image"),
                                   next.isEmpty() ? 1 : next.toInt());
    m_http.send({ url }, this, [this, source, commons, next, done](const HttpReply &reply) {
        if (reply.kind != HttpReply::Ok) {
            done(false, { });
            return;
        }
        const QJsonObject response = parseObject(reply.body);
        const ScenicPage page = commons ? parseCommons(response) : parseNasaSearch(response);
        m_next.insert(source, page.next);
        if (page.items.isEmpty() && next.isEmpty() && page.next.isEmpty()) {
            m_exhausted.insert(source);
            qCInfo(lcScenic).noquote()
                << "skipping" << source << "for this session: nothing usable";
        }
        done(true, page.items);
    });
}

void ScenicClient::download(
    const MediaItem &item, const QString &file, std::function<void(bool)> done, bool original)
{
    if (!item.url.isEmpty()) {
        downloadFrom(item.url, item, file, std::move(done));
        return;
    }
    m_http.send({ nasaAssetUrl(m_endpoints.nasa, item.sourceId) }, this,
        [this, item, file, done, original](const HttpReply &reply) {
            const QUrl url = reply.kind == HttpReply::Ok
                ? pickNasaFile(parseObject(reply.body), item.kind, original)
                : QUrl();
            if (url.isEmpty()) {
                done(false);
                return;
            }
            downloadFrom(url, item, file, done);
        });
}

void ScenicClient::downloadFrom(
    const QUrl &url, const MediaItem &item, const QString &file, std::function<void(bool)> done)
{
    if (!downloadAllowed(url, m_endpoints.downloadOrigins)) {
        qCWarning(lcScenic).noquote() << "not downloading from" << redactUrl(url.toString());
        QTimer::singleShot(0, this, [done] { done(false); });
        return;
    }
    HttpRequest request { url };
    request.saveTo = file;
    request.timeoutMs = 120000;
    request.maxBytes = item.kind == QLatin1String("video") ? kMaxVideoBytes : kMaxImageBytes;
    m_http.send(
        request, this, [done](const HttpReply &reply) { done(reply.kind == HttpReply::Ok); });
}

} // namespace ambient
