// Burn-in protection for what is drawn over the pictures: the clock block (clock, date, playing
// song) and the credits block. They move to another place on the screen at every picture and at
// least every few minutes, drift slowly in between, change their colour while they are out of
// sight, and keep their text readable with a scrim as dark as the picture behind them needs.
#pragma once

#include "settings.h"

#include <QJsonObject>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QString>

#include <optional>

namespace ambient {

enum class Protection { Off, Standard, Strong };
enum class TextColor { White, Shifting, Dim };
// The places a block can take, clockwise from the top left corner: corners and edge centres.
enum class Anchor { TopLeft, Top, TopRight, Right, BottomRight, Bottom, BottomLeft, Left };
constexpr int kAnchorCount = 8;

Protection parseProtection(const QString &protection);
TextColor parseTextColor(const QString &color);
// The anchor of a `clock_position`; nothing for "moving".
std::optional<Anchor> parseAnchor(const QString &position);

// The values a `burn_in_protection` level gives `clock_position`, `text_color` and
// `relocate_minutes`.
QJsonObject protectionPreset(Protection protection);

// Where the credits go while the clock is at `clock`: the other side of the screen, so the two
// never meet. Top and bottom swap; from the middle of the left or right edge the credits go to
// the far corner of the other edge (bottom right, top left), since two blocks side by side in
// the middle would not fit across a screen when each takes nearly half its width.
Anchor creditsAnchor(Anchor clock);
// Where a block at `anchor` sits between the margins: 0, 0.5 or 1 across and down.
QPointF anchorAlignment(Anchor anchor);
// The part of the screen (normalised to 0..1) the clock block or the credits take at most there.
QRectF clockRegion(Anchor anchor);
QRectF creditsRegion(Anchor anchor);

// A picture's luma (0..1, sRGB-encoded) on a small grid, row by row; empty when not known.
struct LumaGrid {
    int width = 0;
    int height = 0;
    QList<double> values;

    bool isEmpty() const;
};

// How bright and busy the picture is behind a region of the screen, sampled over the crops the
// picture shows during its move (normalised picture rectangles).
struct RegionLight {
    double mean = 1.0;
    double spread = 0.0; // standard deviation: how busy it is
    double peak = 1.0; // the brightest cell
};

RegionLight regionLight(const LumaGrid &grid, const QList<QRectF> &crops, const QRectF &region);

// The clock's next anchor, after the places in `recent` (oldest first, the current one last).
// The last kRecentPlaces places are never taken again, so any kRecentPlaces + 1 places in a row
// are all different and no place holds more than one stay in six; nor is the place whose credits
// would stay where they are. Of the places left, the one
// where the clock and the credits sit over the darkest and calmest parts of the picture wins;
// places within kNearTie of it count as alike, and of those the one used longest ago wins. With
// no grid (a video, the fallback) every place is alike, so the one left alone longest wins,
// starting three steps on clockwise.
constexpr int kRecentPlaces = 5;
constexpr double kNearTie = 0.1;
Anchor nextAnchor(const QList<Anchor> &recent, const LumaGrid &grid, const QList<QRectF> &crops);

struct Rgb {
    double r = 1.0;
    double g = 1.0;
    double b = 1.0;

    bool operator==(const Rgb &other) const = default;
};

// The text colour at a relocation step: white always, a cycle of soft tints at a few brightness
// levels, or a dim warm grey.
Rgb textTint(TextColor color, int step);
// WCAG 2 relative luminance of an sRGB colour, and the contrast ratio of two luminances.
double relativeLuminance(Rgb colour);
double contrastRatio(double lighter, double darker);
// The opacity of the black scrim behind text of colour `text` over a picture whose brightest part
// behind it has luma `peak` (0..1, sRGB-encoded): enough for 4.5:1 for the text and 3:1 for its
// fainter lines (80 % opacity), at least the 35 % shade of the original look, at most 90 %.
double scrimOpacity(Rgb text, double peak);

// What the protection does with the current settings.
struct OverlayParams {
    bool moving = true; // false: the clock stays at `fixed`
    Anchor fixed = Anchor::BottomRight;
    TextColor color = TextColor::Shifting;
    qint64 relocateMs = 300000; // the longest stay at one place
    qint64 intervalMs = 45000; // how long one picture shows
    double hiddenShare = 0.0; // the share of each stay the blocks are hidden (strong)
    qint64 fadeMs = 1500; // the fade out and in; 0: the blocks jump
    double driftAmplitude = 24.0; // the drift between moves, in pixels at 1080p
};

OverlayParams overlayParams(const Settings &settings);

// When the blocks move. A state machine over a millisecond clock: relocate() at each picture,
// tick() when nextDeadlineMs() comes. A move fades the blocks out, places them and shows them
// again (with no fade it is a cut); they stay at most relocateMs at one place, and with a hidden
// share they leave the screen for that last part of each stay.
class OverlayPlan {
public:
    // Applies new settings. The first call places the blocks.
    void configure(const OverlayParams &params, qint64 nowMs);
    // The picture now behind the blocks, for the next choice of place and the scrim.
    void setBackdrop(const LumaGrid &grid, const QList<QRectF> &crops);
    // A new picture: the blocks fade out and come back somewhere else.
    void relocate(qint64 nowMs);
    // Does what is due by `nowMs`.
    void tick(qint64 nowMs);
    // When tick() has something to do next.
    qint64 nextDeadlineMs() const;

    Anchor anchor() const;
    bool shown() const;
    // How many times the blocks have been placed; the colour follows it.
    int step() const;
    Rgb tint() const;
    // The scrim behind the clock block and behind the credits at their places.
    double clockScrim() const;
    double creditsScrim() const;
    const OverlayParams &params() const;

private:
    enum class Phase { Shown, FadingOut, Resting };

    void place(qint64 nowMs);
    bool changesOnMove() const;

    OverlayParams m_params;
    LumaGrid m_grid;
    QList<QRectF> m_crops { QRectF(0, 0, 1, 1) };
    Phase m_phase = Phase::Shown;
    Anchor m_anchor = Anchor::BottomRight;
    QList<Anchor> m_recent; // the places taken, oldest first, at most eight
    int m_step = 0;
    qint64 m_placedAt = 0;
    qint64 m_fadeEnd = 0;
};

} // namespace ambient
