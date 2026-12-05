// Where Ambient talks to: the public APIs, the release page, and the hosts media may be
// downloaded from. Tests replace them with PLASMA_AMBIENT_ENDPOINTS (a JSON file); nothing turns
// TLS verification off.
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>

namespace ambient {

struct Endpoints {
    QUrl commons = QUrl(QStringLiteral("https://commons.wikimedia.org/w/api.php"));
    QUrl nasa = QUrl(QStringLiteral("https://images-api.nasa.gov"));
    QUrl releases
        = QUrl(QStringLiteral("https://github.com/Plasma-Bigscreen-Suite/plasma-ambient"));
    // Origins (scheme://host[:port]) media may be downloaded from.
    QStringList downloadOrigins = { QStringLiteral("https://upload.wikimedia.org"),
        QStringLiteral("https://thumb.wikimedia.org"),
        QStringLiteral("https://images-assets.nasa.gov") };
};

// The override file: {"commons": URL, "nasa": URL, "releases": URL, "download_origins": [...]}.
// Every key is optional; an unknown key, a URL that is not http(s) or an origin with a path is an
// error.
std::optional<Endpoints> parseEndpoints(const QByteArray &json, QString *problem);

// Whether a download URL is on the allow-list: its origin must be listed exactly.
bool downloadAllowed(const QUrl &url, const QStringList &origins);

} // namespace ambient
