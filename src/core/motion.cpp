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
    return Style::KenBurns;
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
    Motion motion, const Random &random)
{
    if (image.isEmpty() || view.isEmpty())
        return { QRectF(0, 0, 1, 1), QRectF(0, 0, 1, 1) };
    const Frame frame = frameFor(image, view, faces);

    if (motion == Motion::None || style == Style::Crossfade || style == Style::Still) {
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

    // Ken Burns: zoom in or out by up to 18 % (9 % reduced) and drift between two random spots.
    const double deep = zoomLimit(frame, 1.0 + 0.18 * amount);
    const double shallow = 1.0 + (deep - 1.0) * 0.15;
    const bool zoomIn = random(2) == 0;
    const QRectF wide = place(frame, shallow, uniform(random, 0, 1), uniform(random, 0, 1));
    const QRectF close = place(frame, deep, uniform(random, 0, 1), uniform(random, 0, 1));
    return zoomIn ? MotionPath { wide, close } : MotionPath { close, wide };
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

} // namespace ambient
