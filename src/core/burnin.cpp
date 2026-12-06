#include "burnin.h"

#include "motion.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace ambient {

using namespace Qt::StringLiterals;

namespace {

constexpr std::array kAnchorNames { "top_left", "top", "top_right", "right", "bottom_right",
    "bottom", "bottom_left", "left" };

// The blocks come back this long after the view's fade out has ended, so they never jump while
// still visible.
constexpr qint64 kSettleMs = 100;

Anchor anchorAt(int index)
{
    return static_cast<Anchor>(((index % kAnchorCount) + kAnchorCount) % kAnchorCount);
}

QRectF regionAt(Anchor anchor, double width, double height)
{
    const QPointF align = anchorAlignment(anchor);
    return QRectF(align.x() * (1 - width), align.y() * (1 - height), width, height);
}

double linear(double channel)
{
    return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
}

double encoded(double luminance)
{
    return luminance <= 0.0031308 ? luminance * 12.92
                                  : 1.055 * std::pow(luminance, 1 / 2.4) - 0.055;
}

// The scrim that brings a background of luma `peak` down far enough for `ratio` against text of
// luminance `text`.
double scrimFor(double text, double ratio, double peak)
{
    const double darkest = (text + 0.05) / ratio - 0.05;
    if (darkest <= 0)
        return 1.0;
    const double allowed = encoded(darkest);
    return peak <= allowed ? 0.0 : 1.0 - allowed / peak;
}

double score(const RegionLight &light)
{
    return light.mean + light.spread;
}

} // namespace

Protection parseProtection(const QString &protection)
{
    if (protection == "off"_L1)
        return Protection::Off;
    if (protection == "strong"_L1)
        return Protection::Strong;
    return Protection::Standard;
}

TextColor parseTextColor(const QString &color)
{
    if (color == "white"_L1)
        return TextColor::White;
    if (color == "dim"_L1)
        return TextColor::Dim;
    return TextColor::Shifting;
}

std::optional<Anchor> parseAnchor(const QString &position)
{
    for (int index = 0; index < kAnchorCount; ++index) {
        if (position == QLatin1String(kAnchorNames[index]))
            return anchorAt(index);
    }
    return std::nullopt;
}

QJsonObject protectionPreset(Protection protection)
{
    switch (protection) {
    case Protection::Off:
        return { { u"clock_position"_s, u"bottom_right"_s }, { u"text_color"_s, u"white"_s },
            { u"relocate_minutes"_s, 5 } };
    case Protection::Strong:
        return { { u"clock_position"_s, u"moving"_s }, { u"text_color"_s, u"dim"_s },
            { u"relocate_minutes"_s, 2 } };
    case Protection::Standard:
        break;
    }
    return { { u"clock_position"_s, u"moving"_s }, { u"text_color"_s, u"shifting"_s },
        { u"relocate_minutes"_s, 5 } };
}

Anchor creditsAnchor(Anchor clock)
{
    switch (clock) {
    case Anchor::TopLeft:
        return Anchor::BottomLeft;
    case Anchor::Top:
        return Anchor::Bottom;
    case Anchor::TopRight:
        return Anchor::BottomRight;
    case Anchor::Right:
        return Anchor::TopLeft;
    case Anchor::BottomRight:
        return Anchor::TopRight;
    case Anchor::Bottom:
        return Anchor::Top;
    case Anchor::BottomLeft:
        return Anchor::TopLeft;
    case Anchor::Left:
        break;
    }
    return Anchor::BottomRight;
}

QPointF anchorAlignment(Anchor anchor)
{
    static const std::array<QPointF, kAnchorCount> alignments { QPointF(0, 0), QPointF(0.5, 0),
        QPointF(1, 0), QPointF(1, 0.5), QPointF(1, 1), QPointF(0.5, 1), QPointF(0, 1),
        QPointF(0, 0.5) };
    return alignments[static_cast<int>(anchor)];
}

QRectF clockRegion(Anchor anchor)
{
    return regionAt(anchor, 0.36, 0.30);
}

QRectF creditsRegion(Anchor anchor)
{
    return regionAt(anchor, 0.46, 0.14);
}

bool LumaGrid::isEmpty() const
{
    return width <= 0 || height <= 0 || values.size() != qsizetype(width) * height;
}

RegionLight regionLight(const LumaGrid &grid, const QList<QRectF> &crops, const QRectF &region)
{
    if (grid.isEmpty())
        return { };
    QList<double> cells;
    for (const QRectF &crop : crops) {
        const QRectF behind(crop.x() + region.x() * crop.width(),
            crop.y() + region.y() * crop.height(), region.width() * crop.width(),
            region.height() * crop.height());
        // The cells whose centres lie behind the region, or the one under its centre.
        const int left
            = std::clamp(int(std::ceil(behind.left() * grid.width - 0.5)), 0, grid.width - 1);
        const int right
            = std::clamp(int(std::floor(behind.right() * grid.width - 0.5)), 0, grid.width - 1);
        const int top
            = std::clamp(int(std::ceil(behind.top() * grid.height - 0.5)), 0, grid.height - 1);
        const int bottom
            = std::clamp(int(std::floor(behind.bottom() * grid.height - 0.5)), 0, grid.height - 1);
        for (int y = top; y <= std::max(top, bottom); ++y) {
            for (int x = left; x <= std::max(left, right); ++x)
                cells.append(grid.values.at(qsizetype(y) * grid.width + x));
        }
    }
    RegionLight light;
    double sum = 0;
    light.peak = 0;
    for (const double value : cells) {
        sum += value;
        light.peak = std::max(light.peak, value);
    }
    light.mean = sum / double(cells.size());
    double squares = 0;
    for (const double value : cells)
        squares += (value - light.mean) * (value - light.mean);
    light.spread = std::sqrt(squares / double(cells.size()));
    return light;
}

Anchor nextAnchor(const QList<Anchor> &recent, const LumaGrid &grid, const QList<QRectF> &crops)
{
    const int start = recent.isEmpty() ? static_cast<int>(Anchor::BottomRight)
                                       : static_cast<int>(recent.last()) + 3;
    // How many places ago each candidate was taken; never: further back than any.
    const auto age = [&recent](Anchor anchor) {
        const qsizetype index = recent.lastIndexOf(anchor);
        return index < 0 ? qsizetype(kAnchorCount) + recent.size() : recent.size() - index;
    };
    QList<std::pair<Anchor, double>> candidates;
    double best = 0;
    for (int offset = 0; offset < kAnchorCount; ++offset) {
        const Anchor candidate = anchorAt(start + offset);
        // Not where it was lately, and the credits not where they are now: two clock places
        // share a credits place.
        if (age(candidate) <= kRecentPlaces
            || (!recent.isEmpty() && creditsAnchor(candidate) == creditsAnchor(recent.last())))
            continue;
        const double candidateScore = score(regionLight(grid, crops, clockRegion(candidate)))
            + score(regionLight(grid, crops, creditsRegion(creditsAnchor(candidate))));
        best = candidates.isEmpty() ? candidateScore : std::min(best, candidateScore);
        candidates.append({ candidate, candidateScore });
    }
    // Of the places about as good as the best, the one left alone longest; in clockwise order
    // from three steps on when that is alike too.
    std::optional<Anchor> chosen;
    for (const auto &[candidate, candidateScore] : std::as_const(candidates)) {
        if (candidateScore <= best + kNearTie && (!chosen || age(candidate) > age(*chosen)))
            chosen = candidate;
    }
    return *chosen;
}

Rgb textTint(TextColor color, int step)
{
    static const std::array<Rgb, 6> shifting { Rgb { 1.00, 0.96, 0.88 }, Rgb { 0.80, 0.86, 0.94 },
        Rgb { 0.78, 0.88, 0.80 }, Rgb { 0.95, 0.85, 0.72 }, Rgb { 0.84, 0.80, 0.92 },
        Rgb { 0.90, 0.90, 0.90 } };
    switch (color) {
    case TextColor::White:
        return { };
    case TextColor::Dim:
        return { 0.62, 0.60, 0.56 };
    case TextColor::Shifting:
        break;
    }
    const int count = int(shifting.size());
    return shifting[((step % count) + count) % count];
}

double relativeLuminance(Rgb colour)
{
    return 0.2126 * linear(colour.r) + 0.7152 * linear(colour.g) + 0.0722 * linear(colour.b);
}

double contrastRatio(double lighter, double darker)
{
    return (std::max(lighter, darker) + 0.05) / (std::min(lighter, darker) + 0.05);
}

double scrimOpacity(Rgb text, double peak)
{
    const Rgb faint { text.r * 0.8, text.g * 0.8, text.b * 0.8 };
    const double needed = std::max(scrimFor(relativeLuminance(text), 4.5, peak),
        scrimFor(relativeLuminance(faint), 3.0, peak));
    return std::clamp(needed, 0.35, 0.9);
}

OverlayParams overlayParams(const Settings &settings)
{
    const Protection protection = parseProtection(settings.burnInProtection());
    const bool full = parseMotion(settings.motion()) == Motion::Full;
    const std::optional<Anchor> anchor = parseAnchor(settings.clockPosition());
    OverlayParams params;
    params.moving = !anchor;
    params.fixed = anchor.value_or(Anchor::BottomRight);
    params.color = parseTextColor(settings.textColor());
    params.relocateMs = qint64(settings.relocateMinutes()) * 60000;
    params.intervalMs = qint64(settings.interval()) * 1000;
    params.hiddenShare = protection == Protection::Strong ? 0.25 : 0.0;
    params.fadeMs = full ? 1500 : 0;
    params.driftAmplitude = !full || protection == Protection::Off ? 0.0
        : protection == Protection::Strong                         ? 48.0
                                                                   : 24.0;
    return params;
}

void OverlayPlan::configure(const OverlayParams &params, qint64 nowMs)
{
    m_params = params;
    if (m_step == 0 || (!params.moving && m_anchor != params.fixed)
        || (m_phase == Phase::FadingOut && params.fadeMs == 0))
        place(nowMs);
}

void OverlayPlan::setBackdrop(const LumaGrid &grid, const QList<QRectF> &crops)
{
    m_grid = grid;
    m_crops = crops.isEmpty() ? QList<QRectF> { QRectF(0, 0, 1, 1) } : crops;
}

void OverlayPlan::relocate(qint64 nowMs)
{
    if (m_phase == Phase::FadingOut)
        return;
    if (m_phase == Phase::Resting || m_params.fadeMs == 0 || !changesOnMove()) {
        place(nowMs);
        return;
    }
    m_phase = Phase::FadingOut;
    m_fadeEnd = nowMs + m_params.fadeMs + kSettleMs;
}

void OverlayPlan::tick(qint64 nowMs)
{
    if (m_phase == Phase::FadingOut) {
        if (nowMs >= m_fadeEnd)
            place(nowMs);
        return;
    }
    if (nowMs >= m_placedAt + m_params.relocateMs) {
        relocate(nowMs);
        return;
    }
    if (m_phase == Phase::Shown && nowMs >= nextDeadlineMs())
        m_phase = Phase::Resting;
}

qint64 OverlayPlan::nextDeadlineMs() const
{
    if (m_phase == Phase::FadingOut)
        return m_fadeEnd;
    const qint64 relocateAt = m_placedAt + m_params.relocateMs;
    if (m_phase == Phase::Resting || m_params.hiddenShare <= 0)
        return relocateAt;
    const qint64 stay = std::min(m_params.intervalMs, m_params.relocateMs);
    return std::min(relocateAt, m_placedAt + qint64(double(stay) * (1 - m_params.hiddenShare)));
}

Anchor OverlayPlan::anchor() const
{
    return m_anchor;
}

bool OverlayPlan::shown() const
{
    return m_phase == Phase::Shown;
}

int OverlayPlan::step() const
{
    return m_step;
}

Rgb OverlayPlan::tint() const
{
    return textTint(m_params.color, m_step);
}

double OverlayPlan::clockScrim() const
{
    return scrimOpacity(tint(), regionLight(m_grid, m_crops, clockRegion(m_anchor)).peak);
}

double OverlayPlan::creditsScrim() const
{
    return scrimOpacity(
        tint(), regionLight(m_grid, m_crops, creditsRegion(creditsAnchor(m_anchor))).peak);
}

const OverlayParams &OverlayPlan::params() const
{
    return m_params;
}

void OverlayPlan::place(qint64 nowMs)
{
    m_anchor = m_params.moving ? nextAnchor(m_recent, m_grid, m_crops) : m_params.fixed;
    // A fixed place counts too: moving again starts somewhere else.
    m_recent.append(m_anchor);
    if (m_recent.size() > kAnchorCount)
        m_recent.removeFirst();
    ++m_step;
    m_phase = Phase::Shown;
    m_placedAt = nowMs;
}

bool OverlayPlan::changesOnMove() const
{
    return m_params.moving || m_params.color == TextColor::Shifting;
}

} // namespace ambient
