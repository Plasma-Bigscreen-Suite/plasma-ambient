// Which pictures show: the `min_resolution` setting (which are sharp enough) and the
// `picture_shape` setting (all, or panoramas only). Both are judged on the pixel size of the file
// that is shown (never a smaller preview of it).
//
// min_resolution, with a 2 % allowance on each side:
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
// would be enlarged by a fifth to fill a 4K screen's height. For a panorama the short side is its
// height, which fills the screen's height while it pans: 11000x2160 is 4K, 8000x2000 is not.
//
// picture_shape: any, or panorama: only pictures isPanorama() (motion.h) calls panoramas on this
// screen, the same rule the aerial travel uses: 2.96:1 or wider on a 16:9 screen. A panorama is
// fetched at a copy at least as tall as the screen where the source has one.
#pragma once

#include "media.h"

#include <QSize>
#include <QString>

#include <optional>

namespace ambient {

enum class MinResolution { Any, Hd, FourK, Screen };
enum class PictureShape { Any, Panorama };

MinResolution parseMinResolution(const QString &value);
PictureShape parsePictureShape(const QString &value);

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

// Both settings and the screen they are judged on (physical pixels; empty: kDefaultScreenPixels).
struct PictureFilter {
    MinResolution resolution = MinResolution::Any;
    PictureShape shape = PictureShape::Any;
    QSize screen;
};

// Why a downloaded picture does or does not show. A picture that is neither a panorama nor large
// enough is counted as NotPanorama.
enum class Verdict { Eligible, TooSmall, NotPanorama, UnknownSize };

// The verdict on a picture of `size` (empty: unknown, which shows only when both settings are
// "any"). Videos are not judged: they always show.
Verdict judge(QSize size, const PictureFilter &filter);

// What to download of a picture found at a source, nothing when it cannot be good enough:
// - the item as it is when its usual rendition is good enough, or when its size is unknown and
//   only min_resolution asks (the file is measured once it is here);
// - the item with its larger rendition when only that is good enough;
// - with panoramas only: nothing when the shape is unknown or not a panorama; for a panorama,
//   the copy at least as tall as the screen (else the tallest there is, when min_resolution
//   allows it), so the travel along it is sharp.
// Videos are taken as they are: their size is not known before they are downloaded.
std::optional<MediaItem> renditionFor(const MediaItem &item, const PictureFilter &filter);

// Fewer good-enough pictures than this in the cache, with others there: all of them show, so the
// screen never stays on one picture or the gradient while better ones are fetched.
inline constexpr int kFewestToRotate = 3;

// The cached pictures of the chosen source, for get_state and the settings window.
struct PictureCounts {
    int total = 0;
    int eligible = 0; // good enough for min_resolution (videos always are)
    int tooSmall = 0; // smaller than min_resolution asks
    int unknownSize = 0; // the file's size could not be read
    bool showingAll = false; // too few were good enough: all show (kFewestToRotate)
    int notPanorama = 0; // with panoramas only: pictures of another shape

    bool operator==(const PictureCounts &other) const = default;
};

} // namespace ambient
