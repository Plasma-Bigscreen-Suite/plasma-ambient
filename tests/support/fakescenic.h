// Commons, NASA and their media hosts on one FakeHttp, answering with the recorded fixtures
// rewritten to point at the fake server.
#pragma once

#include "endpoints.h"
#include "fakehttp.h"
#include "sizedpicture.h"

#include <QBuffer>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

namespace fake {

class FakeScenic {
public:
    // Fixture: four featured mountain pictures; Panoramas: made-up ones, four panoramas (two 4K,
    // one over the 40 MB a download may have) and two pictures that are none.
    enum class Commons { Fixture, Panoramas, Empty, Fail };

    explicit FakeScenic(std::optional<QSslConfiguration> tls = std::nullopt) : server(tls)
    {
        server.setHandler([this](const SeenRequest &request) { return answer(request); });
    }

    ambient::Endpoints endpoints() const
    {
        ambient::Endpoints endpoints;
        endpoints.commons = server.url(QStringLiteral("/w/api.php"));
        endpoints.nasa = server.url(QStringLiteral("/nasa"));
        endpoints.downloadOrigins = { server.origin() };
        return endpoints;
    }

    static QByteArray picture()
    {
        QImage image(64, 36, QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        return buffer.data();
    }

    FakeHttp server;
    Commons commons = Commons::Fixture;
    bool failDownloads = false;
    int downloadDelayMs = 0;
    // Downloads come at the sizes the fixtures give (Commons: the original's, the 3840 wide
    // copy's; NASA, which lists none: an original of 5568x3712 and a large copy of 1920x1280),
    // as header-only pictures (sizedPicture).
    bool sizedDownloads = false;

    // The pixel size of the file at `path`, as sizedDownloads serves it.
    QSize sizeOf(const QByteArray &path) const
    {
        if (path.endsWith("~orig.jpg"))
            return { 5568, 3712 };
        if (path.endsWith("~large.jpg"))
            return { 1920, 1280 };
        QJsonArray pages;
        for (const char *name : { "commons/featured-mountains.json", "commons/panoramas.json" }) {
            for (const QJsonValue &page : QJsonDocument::fromJson(fixture(QLatin1String(name)))
                     .object()
                     .value(QStringLiteral("query"))
                     .toObject()
                     .value(QStringLiteral("pages"))
                     .toArray())
                pages.append(page);
        }
        for (const QJsonValue &page : std::as_const(pages)) {
            const QJsonObject info
                = page.toObject().value(QStringLiteral("imageinfo")).toArray().at(0).toObject();
            const auto pathOf = [&info](const char *field) {
                return QUrl(info.value(QLatin1String(field)).toString()).path().toUtf8();
            };
            if (pathOf("url") == path)
                return { info.value(QStringLiteral("width")).toInt(),
                    info.value(QStringLiteral("height")).toInt() };
            if (pathOf("thumburl") == path)
                return { info.value(QStringLiteral("thumbwidth")).toInt(),
                    info.value(QStringLiteral("thumbheight")).toInt() };
        }
        return { };
    }

private:
    QByteArray fixture(const QString &name) const
    {
        QFile file(QStringLiteral(AMBIENT_FIXTURES "/") + name);
        QByteArray body = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        const QByteArray origin = server.origin().toUtf8();
        for (const char *host : { "https://upload.wikimedia.org", "https://thumb.wikimedia.org",
                 "http://images-assets.nasa.gov", "https://images-assets.nasa.gov" })
            body.replace(host, origin);
        return body;
    }

    std::optional<Response> answer(const SeenRequest &request) const
    {
        const QByteArray path = request.path();
        if (path == "/w/api.php") {
            if (commons == Commons::Fail)
                return Response { 503, "busy" };
            if (commons == Commons::Empty)
                return Response { 200, "{\"batchcomplete\":true}" };
            return Response { 200,
                fixture(commons == Commons::Panoramas
                        ? QStringLiteral("commons/panoramas.json")
                        : QStringLiteral("commons/featured-mountains.json")) };
        }
        if (path == "/nasa/search")
            return Response { 200, fixture(QStringLiteral("nasa/search-image.json")) };
        if (path.startsWith("/nasa/asset/"))
            return Response { 200, fixture(QStringLiteral("nasa/asset-image.json")) };
        if (failDownloads)
            return Response { 500, "broken" };
        if (sizedDownloads) {
            return Response { 200, sizedPicture(sizeOf(path)), { { "Content-Type", "image/bmp" } },
                downloadDelayMs };
        }
        return Response { 200, picture(), { { "Content-Type", "image/png" } }, downloadDelayMs };
    }
};

} // namespace fake
