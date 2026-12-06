// The camera move over one picture: aerial (style "kenburns": a steady travel along a panorama,
// or a slow diagonal drift with a gentle zoom), pan, or a still frame. Faces that
// were found in the picture stay inside the frame for the whole move.
#pragma once

#include "random.h"

#include <QList>
#include <QRectF>
#include <QSizeF>
#include <QString>

namespace ambient {

enum class Style { KenBurns, Pan, Crossfade, Still };
enum class Motion { Full, Reduced, None };

Style parseStyle(const QString &style);
Motion parseMotion(const QString &motion);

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

} // namespace ambient
