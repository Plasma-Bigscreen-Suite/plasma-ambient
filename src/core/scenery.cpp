#include "scenery.h"

#include "endpoints.h"
#include "licence.h"

#include <QDate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace ambient {

using namespace Qt::StringLiterals;

namespace {

const QStringList kCodecs { u"vp9"_s, u"h264"_s, u"hevc"_s, u"av1"_s, u"vp8"_s };

bool text(const QJsonObject &object, const char *key, int maximum, QString *out)
{
    const QJsonValue value = object.value(QLatin1String(key));
    *out = value.toString().trimmed();
    return value.isString() && !out->isEmpty() && out->size() <= maximum;
}

bool webPage(const QJsonObject &object, const char *key, QUrl *out)
{
    *out = QUrl(object.value(QLatin1String(key)).toString(), QUrl::StrictMode);
    return out->isValid() && out->scheme() == "https"_L1 && !out->host().isEmpty();
}

bool media(const QJsonObject &object, const char *key, const QStringList &origins, QUrl *out)
{
    *out = QUrl(object.value(QLatin1String(key)).toString(), QUrl::StrictMode);
    return downloadAllowed(*out, origins);
}

bool positive(const QJsonObject &object, const char *key, double *out)
{
    const QJsonValue value = object.value(QLatin1String(key));
    *out = value.toDouble();
    return value.isDouble() && std::isfinite(*out) && *out > 0;
}

std::optional<Rendition> parseRendition(
    const QJsonObject &object, const QStringList &origins, QString *problem)
{
    Rendition rendition;
    double width = 0;
    double height = 0;
    double bytes = 0;
    const QJsonValue depth = object.value("bit_depth"_L1);
    rendition.codec = object.value("codec"_L1).toString();
    rendition.bitDepth = depth.isUndefined() ? 8 : depth.toInt();
    if (!media(object, "url", origins, &rendition.url))
        *problem = u"a rendition's URL is not https on an allowed origin"_s;
    else if (!kCodecs.contains(rendition.codec))
        *problem = u"a rendition has an unknown codec"_s;
    else if (!positive(object, "width", &width) || !positive(object, "height", &height)
        || !positive(object, "bytes", &bytes))
        *problem = u"a rendition lacks its size or byte size"_s;
    else if (rendition.bitDepth != 8 && rendition.bitDepth != 10)
        *problem = u"a rendition has a bit depth other than 8 or 10"_s;
    else {
        rendition.size = QSize(int(width), int(height));
        rendition.bytes = qint64(bytes);
        return rendition;
    }
    return std::nullopt;
}

std::optional<Scene> parseScene(
    const QJsonObject &object, const QStringList &origins, QString *problem)
{
    static const QRegularExpression id(u"^[a-z0-9-]{1,64}$"_s);
    static const QStringList kinds { u"shore"_s, u"stream"_s, u"waterfall"_s };
    Scene scene;
    QString licence;
    scene.id = object.value("id"_L1).toString();
    scene.kind = object.value("kind"_L1).toString();
    if (!id.match(scene.id).hasMatch()) {
        *problem = u"a scene has no valid id"_s;
        return std::nullopt;
    }
    const QString where = u" (scene "_s + scene.id + u')';
    if (!text(object, "title", 200, &scene.title) || !text(object, "place", 200, &scene.place)
        || !text(object, "creator", 200, &scene.creator))
        *problem = u"a title, place or creator is missing"_s;
    else if (!kinds.contains(scene.kind))
        *problem = u"the kind is not shore, stream or waterfall"_s;
    else if (!text(object, "licence", 64, &licence) || !checkLicence(licence, { }).allowed)
        *problem = u"the licence is not on the allow-list"_s;
    else if (!webPage(object, "licence_url", &scene.licenceUrl)
        || !webPage(object, "source_url", &scene.sourceUrl))
        *problem = u"the licence or source page is not an https URL"_s;
    else if (!media(object, "thumbnail", origins, &scene.thumbnail))
        *problem = u"the thumbnail is not https on an allowed origin"_s;
    else if (!positive(object, "duration", &scene.duration) || !positive(object, "fps", &scene.fps))
        *problem = u"the duration or frame rate is missing"_s;
    else if (object.value("renditions"_L1).toArray().isEmpty())
        *problem = u"there is no rendition"_s;
    else
        problem->clear();
    if (!problem->isEmpty()) {
        *problem += where;
        return std::nullopt;
    }
    scene.licence = checkLicence(licence, { }).name;
    for (const QJsonValue &value : object.value("renditions"_L1).toArray()) {
        const std::optional<Rendition> rendition
            = parseRendition(value.toObject(), origins, problem);
        if (!rendition) {
            *problem += where;
            return std::nullopt;
        }
        scene.renditions.append(*rendition);
    }
    return scene;
}

} // namespace

QString Scene::attribution() const
{
    return attributionText(creator, licence, u"Wikimedia Commons"_s);
}

const Scene *Catalogue::find(const QString &id) const
{
    for (const Scene &scene : scenes) {
        if (scene.id == id)
            return &scene;
    }
    return nullptr;
}

std::optional<Catalogue> parseCatalogue(
    const QByteArray &json, const QStringList &origins, QString *problem)
{
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    Catalogue catalogue;
    catalogue.verified = root.value("verified"_L1).toString();
    if (root.value("format"_L1).toInt() != 1) {
        *problem = u"the catalogue is not of format 1"_s;
        return std::nullopt;
    }
    if (!QDate::fromString(catalogue.verified, Qt::ISODate).isValid()) {
        *problem = u"the catalogue has no verification date"_s;
        return std::nullopt;
    }
    QSet<QString> seen;
    for (const QJsonValue &value : root.value("scenes"_L1).toArray()) {
        const std::optional<Scene> scene = parseScene(value.toObject(), origins, problem);
        if (!scene)
            return std::nullopt;
        if (seen.contains(scene->id)) {
            *problem = u"the scene id "_s + scene->id + u" is used twice"_s;
            return std::nullopt;
        }
        seen.insert(scene->id);
        catalogue.scenes.append(*scene);
    }
    return catalogue;
}

int decodeLimit(const QString &codec, int bitDepth)
{
    if (codec == "av1"_L1 || codec == "vp8"_L1 || bitDepth > 8)
        return 1080;
    return 2160;
}

double bitRate(const Rendition &rendition, double duration)
{
    return duration > 0 ? rendition.bytes * 8.0 / duration : 0.0;
}

std::optional<Rendition> chooseRendition(const Scene &scene, QSize screen, int maxHeight)
{
    const int target = screen.isEmpty() ? 1080 : screen.height();
    QList<Rendition> usable;
    for (const Rendition &rendition : scene.renditions) {
        const int height = rendition.size.height();
        if (height <= decodeLimit(rendition.codec, rendition.bitDepth)
            && (maxHeight <= 0 || height <= maxHeight)
            && bitRate(rendition, scene.duration) <= kMaxStreamBitsPerSecond) {
            usable.append(rendition);
        }
    }
    if (usable.isEmpty())
        return std::nullopt;
    // Copies tall enough come first, shortest first; then the others, tallest first.
    const auto better = [target](const Rendition &a, const Rendition &b) {
        const int ha = a.size.height();
        const int hb = b.size.height();
        const bool aFills = ha >= target;
        if (aFills != (hb >= target))
            return aFills;
        if (ha != hb)
            return aFills ? ha < hb : ha > hb;
        const qsizetype ca = kCodecs.indexOf(a.codec);
        const qsizetype cb = kCodecs.indexOf(b.codec);
        if (ca != cb)
            return ca < cb;
        return a.bytes < b.bytes;
    };
    return *std::min_element(usable.begin(), usable.end(), better);
}

ScenePan planScenePan(QSize video, QSizeF view, QSize screen, Motion motion)
{
    ScenePan pan;
    if (video.isEmpty() || view.isEmpty()) {
        pan.width = view.width();
        pan.height = view.height();
        return pan;
    }
    const double cover = std::max(view.width() / video.width(), view.height() / video.height());
    // How far it can be enlarged before a footage pixel is larger than a screen pixel.
    const QSize pixels = screen.isEmpty() ? QSize(1920, 1080) : screen;
    const double native = 1.0
        / std::max(
            double(pixels.width()) / video.width(), double(pixels.height()) / video.height());
    const double zoom = motion == Motion::Full ? std::clamp(native, 1.0, kMaxSceneZoom) : 1.0;
    pan.width = video.width() * cover * zoom;
    pan.height = video.height() * cover * zoom;
    pan.y = (view.height() - pan.height) / 2;
    const double room = pan.width - view.width();
    if (motion != Motion::Full || room < kMinPanRoom * view.width()) {
        // Still: the footage as it covers the view, centred, without the zoom.
        pan.width = video.width() * cover;
        pan.height = video.height() * cover;
        pan.y = (view.height() - pan.height) / 2;
        pan.fromX = pan.toX = (view.width() - pan.width) / 2;
        return pan;
    }
    pan.fromX = 0;
    pan.toX = -room;
    pan.sweepMs = std::max(kMinSweepMs, int(std::lround(room / (kPanSpeed * view.width()) * 1000)));
    return pan;
}

} // namespace ambient
