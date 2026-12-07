// The `min_resolution` setting: which pictures are sharp enough to show. Judged on the pixel size
// of the file that is shown (never a smaller preview of it), with a 2 % allowance on each side:
//
// - any: every picture.
// - hd: long side at least 1920 and short side at least 1080, either way round.
// - 4k: long side at least 3840 and short side at least 2160, either way round.
// - screen: the picture covers the screen at its physical pixel size (the logical size times the
//   device pixel ratio, so 3840x2160 on a 4K television at 225 %) without being enlarged; this
//   one compares like with like: a portrait picture on a landscape screen needs its width to be
//   the screen's width.
//
// hd and 4k are about the picture, not the screen, so a portrait 2160x3840 picture is "4K", though
// on a landscape screen it is enlarged to fill the width. The allowance lets 3840x2140 (a 4K
// picture cropped by a few rows) count as 4K; a 4000x1800 panorama does not, because its short side
// would be enlarged by a fifth to fill a 4K screen's height.
#pragma once

#include "media.h"

#include <QSize>
#include <QString>

#include <optional>

namespace ambient {

enum class MinResolution { Any, Hd, FourK, Screen };

MinResolution parseMinResolution(const QString &value);

// How much short a side may fall and still count: 2 %.
inline constexpr double kResolutionAllowance = 0.02;

// The screen used for `screen` while the real one is not known.
inline constexpr QSize kDefaultScreenPixels { 1920, 1080 };

enum class Fit {
    Yes, // good enough
    No, // known and too small
    Unknown, // the size is not known
};

// A screen's physical pixel size from its logical size and device pixel ratio. The compositor
// rounds the logical size (3840 / 2.25 = 1706.67 becomes 1707), so a product that is not whole
// is taken to the nearest multiple of 8, which every common panel size is: 3840, not 3840.75.
QSize physicalPixels(QSize logical, double devicePixelRatio);

// Whether a picture of `size` (empty: unknown) is good enough. `screen` is the output's physical
// pixel size; an empty one counts as kDefaultScreenPixels.
Fit fitsResolution(QSize size, MinResolution option, QSize screen);

// What to download of a picture found at a source: the item as it is when its usual rendition is
// good enough (or its size is unknown: the file is measured once it is here), the item with its
// larger rendition when only that is, nothing when neither is. Videos are taken as they are: their
// size is not known before they are downloaded.
std::optional<MediaItem> renditionFor(const MediaItem &item, MinResolution option, QSize screen);

// Fewer good-enough pictures than this in the cache, with others there: all of them show, so the
// screen never stays on one picture or the gradient while better ones are fetched.
inline constexpr int kFewestToRotate = 3;

// The cached pictures of the chosen source, for get_state and the settings window.
struct PictureCounts {
    int total = 0;
    int eligible = 0; // good enough for min_resolution (videos always are)
    int tooSmall = 0;
    int unknownSize = 0; // the file's size could not be read
    bool showingAll = false; // too few were good enough: all show (kFewestToRotate)

    bool operator==(const PictureCounts &other) const = default;
};

} // namespace ambient
