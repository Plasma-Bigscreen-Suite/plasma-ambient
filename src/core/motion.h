// The camera move over one picture: aerial (style "kenburns": a steady travel along a panorama,
// or a slow diagonal drift with a gentle zoom), pan, a still frame, or "panorama": the aerial
// travel for a panorama and a still frame for every other picture. Faces that were found in the
// picture stay inside the frame for the whole move.
#pragma once

#include "random.h"

#include <QList>
#include <QRectF>
#include <QSizeF>
#include <QString>

namespace ambient {

enum class Style { KenBurns, Pan, Crossfade, Still, Panorama };
enum class Motion { Full, Reduced, None };

Style parseStyle(const QString &style);
Motion parseMotion(const QString &motion);

// A picture whose frame, filling the view's height, shows this share of its width or less is a
// panorama; the aerial travel goes along it.
inline constexpr double kPanoramaShare = 0.6;

// Whether a picture (pixel size) is a panorama on a view (any size of that shape): at least
// 1 / kPanoramaShare times as wide, relative to its height, as the view. On a 16:9 screen that
// is 2.96:1 or wider (3000x1000 is, 2.9:1 is not). Only wide pictures count: a tall picture is no
// panorama, though the aerial travel goes along it too. An empty size is none.
bool isPanorama(QSizeF image, QSizeF view);

// Rectangles are in picture coordinates normalised to 0..1 on each axis.
struct MotionPath {
    QRectF from;
    QRectF to;
};

// image and view are pixel sizes; faces are normalised boxes. `seconds` is how long the move
// lasts, which limits the speed of an aerial travel; 0 leaves it free.
MotionPath planMotion(QSizeF image, QSizeF view, const QList<QRectF> &faces, Style style,
    Motion motion, const Random &random, double seconds = 0);

// How the view shows one frame of the path: the picture item is laid out view.width() wide (its
// height keeps the picture's aspect), scaled by `scale` around its top-left corner and moved
// by (x, y). The GPU interpolates between two of these; nothing is computed per frame.
struct ItemTransform {
    double width = 0;
    double height = 0;
    double scale = 1;
    double x = 0;
    double y = 0;
};

ItemTransform itemTransform(const QRectF &crop, QSizeF image, QSizeF view);

// The crop a fraction `t` (0..1) of the way along a path.
QRectF cropAt(const MotionPath &path, double t);

// The largest texture side decoded, in device pixels; most GPUs take 8192 or more.
constexpr double kMaxTextureSide = 8192;

// The size (in the view's logical pixels, as QML's Image.sourceSize takes it; Qt decodes at that
// times the device pixel ratio) to decode a picture at for a move between two transforms: enough
// for the deepest zoom, never more than the picture has, and never more than kMaxTextureSide
// device pixels a side. A smaller texture is stretched over the item: softer, never smaller.
QSizeF decodeSize(
    const ItemTransform &from, const ItemTransform &to, QSizeF image, double devicePixelRatio);

} // namespace ambient
