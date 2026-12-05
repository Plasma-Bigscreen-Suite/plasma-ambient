#include "drift.h"

#include <cmath>
#include <numbers>

namespace ambient {

QPointF driftOffset(qint64 epochSeconds, double amplitude)
{
    constexpr qint64 xPeriod = 7 * 60;
    constexpr qint64 yPeriod = 11 * 60;
    constexpr qint64 cycle = xPeriod * yPeriod / 60; // the least common multiple: 4620 s
    const double t = static_cast<double>(((epochSeconds % cycle) + cycle) % cycle);
    return QPointF(amplitude * std::sin(2 * std::numbers::pi * t / xPeriod),
        amplitude * std::sin(2 * std::numbers::pi * t / yPeriod));
}

} // namespace ambient
