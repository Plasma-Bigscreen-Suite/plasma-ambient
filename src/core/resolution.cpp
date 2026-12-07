#include "resolution.h"

#include "motion.h"

#include <algorithm>
#include <cmath>

namespace ambient {

namespace {

using namespace Qt::StringLiterals;

// At least `needed`, less the allowance.
bool atLeast(int side, int needed)
{
    return side >= needed * (1.0 - kResolutionAllowance);
}

} // namespace

PictureShape parsePictureShape(const QString &value)
{
    return value == "panorama"_L1 ? PictureShape::Panorama : PictureShape::Any;
}

MinResolution parseMinResolution(const QString &value)
{
    if (value == "hd"_L1)
        return MinResolution::Hd;
    if (value == "4k"_L1)
        return MinResolution::FourK;
    if (value == "screen"_L1)
        return MinResolution::Screen;
    return MinResolution::Any;
}

QSize physicalPixels(QSize logical, double devicePixelRatio)
{
    if (logical.isEmpty())
        return { };
    const auto side = [devicePixelRatio](int length) {
        const double pixels = length * devicePixelRatio;
        return pixels == std::floor(pixels) ? int(pixels) : int(std::lround(pixels / 8) * 8);
    };
    return { side(logical.width()), side(logical.height()) };
}

Fit fitsResolution(QSize size, MinResolution option, QSize screen)
{
    if (option == MinResolution::Any)
        return Fit::Yes;
    if (size.isEmpty())
        return Fit::Unknown;
    bool fits = false;
    if (option == MinResolution::Screen) {
        const QSize target = screen.isEmpty() ? kDefaultScreenPixels : screen;
        fits = atLeast(size.width(), target.width()) && atLeast(size.height(), target.height());
    } else {
        const int longSide = std::max(size.width(), size.height());
        const int shortSide = std::min(size.width(), size.height());
        const bool hd = option == MinResolution::Hd;
        fits = atLeast(longSide, hd ? 1920 : 3840) && atLeast(shortSide, hd ? 1080 : 2160);
    }
    return fits ? Fit::Yes : Fit::No;
}

Verdict judge(QSize size, const PictureFilter &filter)
{
    const bool any = filter.resolution == MinResolution::Any && filter.shape == PictureShape::Any;
    if (any)
        return Verdict::Eligible;
    if (size.isEmpty())
        return Verdict::UnknownSize;
    const QSize screen = filter.screen.isEmpty() ? kDefaultScreenPixels : filter.screen;
    if (filter.shape == PictureShape::Panorama && !isPanorama(size, screen))
        return Verdict::NotPanorama;
    return fitsResolution(size, filter.resolution, screen) == Fit::Yes ? Verdict::Eligible
                                                                       : Verdict::TooSmall;
}

std::optional<MediaItem> renditionFor(const MediaItem &item, const PictureFilter &filter)
{
    if (item.kind == "video"_L1)
        return item;
    const QSize screen = filter.screen.isEmpty() ? kDefaultScreenPixels : filter.screen;
    const auto sharp
        = [&](QSize size) { return fitsResolution(size, filter.resolution, screen) == Fit::Yes; };
    MediaItem full = item;
    full.url = item.fullUrl;
    full.size = item.fullSize;
    const bool hasFull = !item.fullUrl.isEmpty();
    if (filter.shape == PictureShape::Any) {
        if (fitsResolution(item.size, filter.resolution, screen) != Fit::No)
            return item;
        if (hasFull && sharp(item.fullSize))
            return full;
        return std::nullopt;
    }
    // Panoramas only: the shape is the same in every copy.
    if (!isPanorama(item.size.isEmpty() ? item.fullSize : item.size, screen))
        return std::nullopt;
    const auto tallEnough
        = [&](QSize size) { return sharp(size) && atLeast(size.height(), screen.height()); };
    if (tallEnough(item.size))
        return item;
    if (hasFull && tallEnough(item.fullSize))
        return full;
    // Not as tall as the screen anywhere: the taller copy, if min_resolution allows it.
    const bool fullTaller = hasFull && item.fullSize.height() > item.size.height();
    if (fullTaller && sharp(item.fullSize))
        return full;
    if (sharp(item.size))
        return item;
    return std::nullopt;
}

} // namespace ambient
