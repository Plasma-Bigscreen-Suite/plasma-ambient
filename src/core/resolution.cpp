#include "resolution.h"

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

std::optional<MediaItem> renditionFor(const MediaItem &item, MinResolution option, QSize screen)
{
    if (item.kind == "video"_L1)
        return item;
    if (fitsResolution(item.size, option, screen) != Fit::No)
        return item;
    if (!item.fullUrl.isEmpty() && fitsResolution(item.fullSize, option, screen) == Fit::Yes) {
        MediaItem full = item;
        full.url = item.fullUrl;
        full.size = item.fullSize;
        return full;
    }
    return std::nullopt;
}

} // namespace ambient
