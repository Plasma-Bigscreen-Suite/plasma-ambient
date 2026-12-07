#include "motion.h"

#include <algorithm>

namespace ambient {

using namespace Qt::StringLiterals;

Style parseStyle(const QString &style)
{
    if (style == "pan"_L1)
        return Style::Pan;
    if (style == "crossfade"_L1)
        return Style::Crossfade;
    if (style == "still"_L1)
        return Style::Still;
    if (style == "panorama"_L1)
        return Style::Panorama;
    return Style::KenBurns;
}

bool isPanorama(QSizeF image, QSizeF view)
{
    if (image.isEmpty() || view.isEmpty())
        return false;
    // The frame's share of the width: (view aspect) / (picture aspect).
    return view.width() * image.height() <= kPanoramaShare * view.height() * image.width();
}

Motion parseMotion(const QString &motion)
{
    if (motion == "reduced"_L1)
        return Motion::Reduced;
    if (motion == "none"_L1)
        return Motion::None;
    return Motion::Full;
}

namespace {

// The fastest an aerial travel goes, in pixels a second at 1080p.
constexpr double kPace = 40.0;

// Where a crop of `size` may start on one axis so that [faceLow, faceHigh] stays inside it.
struct Range {
    double low;
    double high;
};

Range allowed(double size, double faceLow, double faceHigh)
{
    const double low = std::max(0.0, faceHigh - size);
    const double high = std::min(1.0 - size, faceLow);
    if (low <= high)
        return { low, high };
    // The faces do not fit: centre on them as well as the picture allows.
    const double centred = std::clamp((faceLow + faceHigh - size) / 2, 0.0, 1.0 - size);
    return { centred, centred };
}

struct Frame {
    QSizeF cover; // the largest crop with the view's aspect, at zoom 1
    QRectF faces; // the union of the faces, or the whole picture when there are none
    bool hasFaces = false;
};

Frame frameFor(QSizeF image, QSizeF view, const QList<QRectF> &faces)
{
    Frame frame;
    const double viewAspect = view.width() / view.height();
    const double imageAspect = image.width() / image.height();
    if (imageAspect > viewAspect)
        frame.cover = QSizeF(viewAspect / imageAspect, 1.0);
    else
        frame.cover = QSizeF(1.0, imageAspect / viewAspect);
    for (const QRectF &face : faces) {
        const QRectF clipped = face.intersected(QRectF(0, 0, 1, 1));
        if (clipped.isEmpty())
            continue;
        frame.faces = frame.hasFaces ? frame.faces.united(clipped) : clipped;
        frame.hasFaces = true;
    }
    if (!frame.hasFaces)
        frame.faces = QRectF(0.5, 0.5, 0, 0);
    return frame;
}

QRectF place(const Frame &frame, double zoom, double pickX, double pickY)
{
    const QSizeF size = frame.cover / zoom;
    const Range x = frame.hasFaces ? allowed(size.width(), frame.faces.left(), frame.faces.right())
                                   : Range { 0.0, 1.0 - size.width() };
    const Range y = frame.hasFaces ? allowed(size.height(), frame.faces.top(), frame.faces.bottom())
                                   : Range { 0.0, 1.0 - size.height() };
    return QRectF(x.low + (x.high - x.low) * pickX, y.low + (y.high - y.low) * pickY, size.width(),
        size.height());
}

// The deepest zoom at which the faces still fit, never below 1.
double zoomLimit(const Frame &frame, double wanted)
{
    if (!frame.hasFaces)
        return wanted; // faces kept have a size: empty boxes are dropped in frameFor
    const double fit = std::min(
        frame.cover.width() / frame.faces.width(), frame.cover.height() / frame.faces.height());
    return std::clamp(fit, 1.0, wanted);
}

} // namespace

MotionPath planMotion(QSizeF image, QSizeF view, const QList<QRectF> &faces, Style style,
    Motion motion, const Random &random, double seconds)
{
    if (image.isEmpty() || view.isEmpty())
        return { QRectF(0, 0, 1, 1), QRectF(0, 0, 1, 1) };
    const Frame frame = frameFor(image, view, faces);

    // "panorama" is still for every picture but a panorama, which travels as in aerial.
    const bool panorama = isPanorama(image, view);
    if (motion == Motion::None || style == Style::Crossfade || style == Style::Still
        || (style == Style::Panorama && !panorama)) {
        const QRectF still = place(frame, 1.0, 0.5, 0.5);
        return { still, still };
    }

    const double amount = motion == Motion::Full ? 1.0 : 0.5;
    if (style == Style::Pan) {
        const double zoom = zoomLimit(frame, 1.0 + 0.15 * amount);
        // Pan along the axis with room to move; with the picture's aspect equal to the view's,
        // the zoom leaves room on both and the pan goes sideways.
        const bool sideways = frame.cover.width() < 1.0 || frame.cover.height() >= 1.0;
        const double start = random(2) == 0 ? 0.0 : 1.0;
        const double across = uniform(random, 0.25, 0.75);
        const double travel = 0.5 + (1.0 - 0.5) * amount; // how much of the room the pan uses
        const double begin = 0.5 + (start - 0.5) * travel;
        const double end = 0.5 - (start - 0.5) * travel;
        if (sideways)
            return { place(frame, zoom, begin, across), place(frame, zoom, end, across) };
        return { place(frame, zoom, across, begin), place(frame, zoom, across, end) };
    }

    // Aerial (the style is called kenburns), and a panorama in "panorama": the picture is never
    // still and moves at a steady pace. A panorama, or a picture much taller than the view,
    // travels along its long side from one end to the other; any other picture drifts diagonally
    // across a slightly larger frame while it zooms gently in or out.
    // The share of the room the move uses: never faster than the steady pace, so a short
    // interval does not race across. `room` is the whole travel in view pixels.
    const auto share = [&](double room) {
        const double pace = seconds > 0 ? kPace * view.height() / 1080 * seconds / room : 1.0;
        return std::min(0.5 + 0.5 * amount, pace);
    };
    const bool sideways = panorama;
    if (panorama || frame.cover.height() <= kPanoramaShare) {
        const double room = sideways
            ? (1 - frame.cover.width()) * view.width() / frame.cover.width()
            : (1 - frame.cover.height()) * view.height() / frame.cover.height();
        const double start = random(2) == 0 ? 0.0 : 1.0;
        const double begin = 0.5 + (start - 0.5) * share(room);
        const double end = 0.5 - (start - 0.5) * share(room);
        if (sideways)
            return { place(frame, 1.0, begin, 0.5), place(frame, 1.0, end, 0.5) };
        return { place(frame, 1.0, 0.5, begin), place(frame, 1.0, 0.5, end) };
    }
    const double deep = zoomLimit(frame, 1.0 + 0.16 * amount);
    const double shallow = 1.0 + (deep - 1.0) * 0.6;
    const bool zoomIn = random(2) == 0;
    const double startX = random(2) == 0 ? 0.0 : 1.0;
    const double startY = random(2) == 0 ? 0.0 : 1.0;
    const double travel = share((1 - 1 / deep) * view.width());
    const auto at = [&](double zoom, double end) {
        return place(
            frame, zoom, 0.5 + (startX - 0.5) * travel * end, 0.5 + (startY - 0.5) * travel * end);
    };
    return zoomIn ? MotionPath { at(shallow, 1), at(deep, -1) }
                  : MotionPath { at(deep, 1), at(shallow, -1) };
}

ItemTransform itemTransform(const QRectF &crop, QSizeF image, QSizeF view)
{
    if (image.isEmpty())
        image = view; // not known yet: the picture is shown as if it had the view's shape
    ItemTransform transform;
    transform.width = view.width();
    transform.height = view.width() * image.height() / image.width();
    transform.scale = view.height() / (crop.height() * transform.height);
    transform.x = -transform.scale * crop.x() * transform.width;
    transform.y = -transform.scale * crop.y() * transform.height;
    return transform;
}

QRectF cropAt(const MotionPath &path, double t)
{
    const QRectF &a = path.from;
    const QRectF &b = path.to;
    return QRectF(a.x() + (b.x() - a.x()) * t, a.y() + (b.y() - a.y()) * t,
        a.width() + (b.width() - a.width()) * t, a.height() + (b.height() - a.height()) * t);
}

QSizeF decodeSize(
    const ItemTransform &from, const ItemTransform &to, QSizeF image, double devicePixelRatio)
{
    const double ratio = devicePixelRatio > 0 ? devicePixelRatio : 1.0;
    const double scale = std::max(from.scale, to.scale);
    QSizeF device(from.width * scale * ratio, from.height * scale * ratio);
    if (!image.isEmpty())
        device = device.boundedTo(image);
    const double side = std::max(device.width(), device.height());
    if (side > kMaxTextureSide)
        device *= kMaxTextureSide / side;
    return QSizeF(std::max(1.0, device.width() / ratio), std::max(1.0, device.height() / ratio));
}

} // namespace ambient
