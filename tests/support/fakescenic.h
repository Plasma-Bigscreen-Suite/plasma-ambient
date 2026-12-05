// Commons, NASA and their media hosts on one FakeHttp, answering with the recorded fixtures
// rewritten to point at the fake server.
#pragma once

#include "endpoints.h"
#include "fakehttp.h"

#include <QBuffer>
#include <QFile>
#include <QImage>

namespace fake {

class FakeScenic {
public:
    enum class Commons { Fixture, Empty, Fail };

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
            return Response { 200, fixture(QStringLiteral("commons/featured-mountains.json")) };
        }
        if (path == "/nasa/search")
            return Response { 200, fixture(QStringLiteral("nasa/search-image.json")) };
        if (path.startsWith("/nasa/asset/"))
            return Response { 200, fixture(QStringLiteral("nasa/asset-image.json")) };
        if (failDownloads)
            return Response { 500, "broken" };
        return Response { 200, picture(), { { "Content-Type", "image/png" } }, downloadDelayMs };
    }
};

} // namespace fake
