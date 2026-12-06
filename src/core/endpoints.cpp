#include "endpoints.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace ambient {

using namespace Qt::StringLiterals;

namespace {

QString originOf(const QUrl &url)
{
    QString origin = url.scheme() + u"://"_s + url.host();
    if (url.port() != -1)
        origin += u':' + QString::number(url.port());
    return origin;
}

bool webUrl(const QUrl &url)
{
    return url.isValid() && (url.scheme() == "https"_L1 || url.scheme() == "http"_L1)
        && !url.host().isEmpty() && url.userInfo().isEmpty();
}

} // namespace

std::optional<Endpoints> parseEndpoints(const QByteArray &json, QString *problem)
{
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject()) {
        *problem = u"the endpoints file is not a JSON object"_s;
        return std::nullopt;
    }
    Endpoints endpoints;
    const QJsonObject object = document.object();
    for (auto it = object.begin(); it != object.end(); ++it) {
        const QString key = it.key();
        if (key == "download_origins"_L1) {
            endpoints.downloadOrigins.clear();
            for (const QJsonValue &value : it.value().toArray()) {
                const QUrl origin(value.toString(), QUrl::StrictMode);
                if (!webUrl(origin) || originOf(origin) != value.toString()) {
                    *problem = u"download_origins holds something that is not an origin"_s;
                    return std::nullopt;
                }
                endpoints.downloadOrigins.append(value.toString());
            }
            continue;
        }
        QUrl *target = key == "commons"_L1 ? &endpoints.commons
            : key == "nasa"_L1             ? &endpoints.nasa
            : key == "releases"_L1         ? &endpoints.releases
                                           : nullptr;
        if (!target) {
            *problem = u"unknown key in the endpoints file: "_s + key.left(64);
            return std::nullopt;
        }
        const QUrl url(it.value().toString(), QUrl::StrictMode);
        if (!webUrl(url)) {
            *problem = key + u" is not an http or https URL"_s;
            return std::nullopt;
        }
        *target = url;
    }
    return endpoints;
}

bool downloadAllowed(const QUrl &url, const QStringList &origins)
{
    return webUrl(url) && origins.contains(originOf(url));
}

} // namespace ambient
