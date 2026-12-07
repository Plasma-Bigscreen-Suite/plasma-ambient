#include "burnin.h"

#include <QTest>

#include <random>
#include <set>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

const QStringList collections = { u"all"_s };

Settings with(const QJsonObject &arguments)
{
    const ConfigureResult result = configure(Settings(), arguments, collections);
    Q_ASSERT(result.ok);
    return result.settings;
}

// A grid whose left `darkColumns` columns are black and the rest white.
LumaGrid split(int width, int height, int darkColumns)
{
    LumaGrid grid { width, height, { } };
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x)
            grid.values.append(x < darkColumns ? 0.0 : 1.0);
    }
    return grid;
}

// What nextAnchor() weighs for a place: how bright and busy it is behind both blocks.
double placeScore(const LumaGrid &grid, const QList<QRectF> &crops, Anchor anchor)
{
    const RegionLight clock = regionLight(grid, crops, clockRegion(anchor));
    const RegionLight credits = regionLight(grid, crops, creditsRegion(creditsAnchor(anchor)));
    return clock.mean + clock.spread + credits.mean + credits.spread;
}

double encodedToLuminance(double value)
{
    return relativeLuminance({ value, value, value });
}

OverlayParams params(bool moving, TextColor color, qint64 fadeMs, double hiddenShare = 0)
{
    OverlayParams p;
    p.moving = moving;
    p.fixed = Anchor::Left;
    p.color = color;
    p.relocateMs = 300000;
    p.intervalMs = 45000;
    p.fadeMs = fadeMs;
    p.hiddenShare = hiddenShare;
    return p;
}

} // namespace

class TestBurnIn : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void parsesNames()
    {
        QCOMPARE(parseProtection(u"off"_s), Protection::Off);
        QCOMPARE(parseProtection(u"strong"_s), Protection::Strong);
        QCOMPARE(parseProtection(u"standard"_s), Protection::Standard);
        QCOMPARE(parseProtection(u"other"_s), Protection::Standard);
        QCOMPARE(parseTextColor(u"white"_s), TextColor::White);
        QCOMPARE(parseTextColor(u"dim"_s), TextColor::Dim);
        QCOMPARE(parseTextColor(u"shifting"_s), TextColor::Shifting);
        QCOMPARE(parseAnchor(u"moving"_s), std::nullopt);
        QCOMPARE(parseAnchor(u"top_left"_s), Anchor::TopLeft);
        QCOMPARE(parseAnchor(u"left"_s), Anchor::Left);
        QCOMPARE(parseAnchor(u"bottom_right"_s), Anchor::BottomRight);
        // Every position the settings accept is an anchor, apart from "moving".
        const QStringList positions
            = QString::fromLatin1(findSettingKey(u"clock_position"_s)->choices).split(u'|');
        QCOMPARE(positions.size(), kAnchorCount + 1);
        for (const QString &position : positions)
            QCOMPARE(parseAnchor(position).has_value(), position != u"moving"_s);
    }

    void presetsAreValidSettings()
    {
        for (const Protection level :
            { Protection::Off, Protection::Standard, Protection::Strong }) {
            const QJsonObject preset = protectionPreset(level);
            QCOMPARE(preset.size(), 3);
            QVERIFY(configure(Settings(), preset, collections).ok);
        }
        QCOMPARE(protectionPreset(Protection::Off).value(u"text_color"_s).toString(), u"white"_s);
        QCOMPARE(protectionPreset(Protection::Strong).value(u"relocate_minutes"_s).toInt(), 2);
        // The default settings are the standard level.
        const QJsonObject standard = protectionPreset(Protection::Standard);
        for (auto it = standard.begin(); it != standard.end(); ++it)
            QCOMPARE(Settings().toJson().value(it.key()), it.value());
    }

    void creditsGoToTheOtherSide()
    {
        for (int index = 0; index < kAnchorCount; ++index) {
            const auto clock = static_cast<Anchor>(index);
            const Anchor credits = creditsAnchor(clock);
            QVERIFY(credits != clock);
            QVERIFY(!clockRegion(clock).intersects(creditsRegion(credits)));
            // Never side by side: one is above the other, whatever their widths.
            const QRectF clockBand = clockRegion(clock);
            const QRectF creditsBand = creditsRegion(credits);
            QVERIFY(
                clockBand.bottom() <= creditsBand.top() || creditsBand.bottom() <= clockBand.top());
            for (const QRectF &region : { clockRegion(clock), creditsRegion(credits) })
                QVERIFY(QRectF(0, 0, 1, 1).contains(region));
        }
        QCOMPARE(creditsAnchor(Anchor::TopLeft), Anchor::BottomLeft);
        QCOMPARE(creditsAnchor(Anchor::Left), Anchor::BottomRight);
        QCOMPARE(creditsAnchor(Anchor::Right), Anchor::TopLeft);
        QCOMPARE(anchorAlignment(Anchor::TopLeft), QPointF(0, 0));
        QCOMPARE(anchorAlignment(Anchor::Bottom), QPointF(0.5, 1));
        QCOMPARE(anchorAlignment(Anchor::Right), QPointF(1, 0.5));
    }

    void gridsKnowWhenTheyAreEmpty()
    {
        QVERIFY(LumaGrid().isEmpty());
        QVERIFY((LumaGrid { 2, 1, { 0.5 } }).isEmpty());
        QVERIFY(!(LumaGrid { 1, 1, { 0.5 } }).isEmpty());
    }

    void regionLightReadsWhatIsBehind()
    {
        const LumaGrid grid = split(10, 4, 5);
        // Nothing known: as bright as it gets.
        const RegionLight unknown
            = regionLight(LumaGrid(), { QRectF(0, 0, 1, 1) }, QRectF(0, 0, 0.5, 1));
        QCOMPARE(unknown.mean, 1.0);
        QCOMPARE(unknown.peak, 1.0);
        const RegionLight left = regionLight(grid, { QRectF(0, 0, 1, 1) }, QRectF(0, 0, 0.5, 1));
        QCOMPARE(left.mean, 0.0);
        QCOMPARE(left.peak, 0.0);
        QCOMPARE(left.spread, 0.0);
        const RegionLight whole = regionLight(grid, { QRectF(0, 0, 1, 1) }, QRectF(0, 0, 1, 1));
        QCOMPARE(whole.mean, 0.5);
        QCOMPARE(whole.spread, 0.5);
        QCOMPARE(whole.peak, 1.0);
        // The view shows the left half of the picture: its right side is still dark.
        const RegionLight cropped
            = regionLight(grid, { QRectF(0, 0, 0.5, 1) }, QRectF(0.5, 0, 0.5, 1));
        QCOMPARE(cropped.peak, 0.0);
        // Over a move to the right half, the bright end counts too.
        const RegionLight moving = regionLight(
            grid, { QRectF(0, 0, 0.5, 1), QRectF(0.5, 0, 0.5, 1) }, QRectF(0.5, 0, 0.5, 1));
        QCOMPARE(moving.peak, 1.0);
        // A region smaller than a cell reads the cell it is in.
        const RegionLight tiny
            = regionLight(grid, { QRectF(0, 0, 1, 1) }, QRectF(0.91, 0.3, 0.01, 0.01));
        QCOMPARE(tiny.mean, 1.0);
    }

    void withoutAPictureTheAnchorsRotateThroughAllPlaces()
    {
        QList<Anchor> recent;
        for (int step = 0; step < 3 * kAnchorCount; ++step)
            recent.append(nextAnchor(recent, LumaGrid(), { }));
        // All eight places in the first eight moves, and then again in the next eight.
        for (int round = 0; round < 3; ++round) {
            const QList<Anchor> eight = recent.mid(round * kAnchorCount, kAnchorCount);
            QCOMPARE(int(std::set<Anchor>(eight.begin(), eight.end()).size()), kAnchorCount);
        }
        QCOMPARE(nextAnchor({ }, LumaGrid(), { }), Anchor::BottomRight);
        QCOMPARE(nextAnchor({ Anchor::BottomRight }, LumaGrid(), { }), Anchor::Left);
        // A picture that is the same everywhere changes nothing.
        const LumaGrid even { 2, 2, { 0.4, 0.4, 0.4, 0.4 } };
        QCOMPARE(nextAnchor({ Anchor::BottomRight }, even, { QRectF(0, 0, 1, 1) }),
            nextAnchor({ Anchor::BottomRight }, LumaGrid(), { }));
    }

    void theBlocksAvoidTheBrightSideFirst()
    {
        // Dark on the left, bright on the right: the first two places are the two where the
        // clock and the credits are both over the dark side, then the darkest of the rest.
        const LumaGrid grid = split(20, 10, 9);
        const QList<QRectF> crops { QRectF(0, 0, 1, 1) };
        QList<Anchor> recent { nextAnchor({ }, grid, crops) };
        QCOMPARE(recent.last(), Anchor::BottomLeft);
        recent.append(nextAnchor(recent, grid, crops));
        QCOMPARE(recent.last(), Anchor::TopLeft);
        // Not back to the bottom left: it was there too recently.
        const Anchor third = nextAnchor(recent, grid, crops);
        QVERIFY(third != Anchor::BottomLeft && third != Anchor::TopLeft);
    }

    void ofPlacesAlikeTheOneLeftLongestWins()
    {
        const LumaGrid even { 2, 2, { 0.4, 0.4, 0.4, 0.4 } };
        // Every place used, the top left longest ago: it is the one, though clockwise order from
        // three steps on would give the top right.
        const QList<Anchor> recent { Anchor::TopLeft, Anchor::Top, Anchor::TopRight, Anchor::Right,
            Anchor::BottomRight, Anchor::Bottom, Anchor::BottomLeft, Anchor::Left };
        QCOMPARE(nextAnchor(recent, even, { QRectF(0, 0, 1, 1) }), Anchor::TopLeft);
        QCOMPARE(nextAnchor(recent, LumaGrid(), { }), Anchor::TopLeft);
    }

    void placesSpreadTheWear_data()
    {
        QTest::addColumn<int>("kind");
        QTest::newRow("no picture") << 0;
        QTest::newRow("one picture, dark left") << 1;
        QTest::newRow("one picture, dark top left corner") << 2;
        QTest::newRow("one picture, bright top") << 3;
        QTest::newRow("a different picture each time") << 4;
        QTest::newRow("random pictures") << 5;
    }

    void placesSpreadTheWear()
    {
        QFETCH(int, kind);
        std::mt19937 random(7);
        std::uniform_real_distribution<double> luma(0.0, 1.0);
        const QList<QRectF> crops { QRectF(0, 0, 1, 1) };
        const auto gridFor = [&](int step) {
            LumaGrid grid { 16, 9, { } };
            for (int y = 0; y < grid.height; ++y) {
                for (int x = 0; x < grid.width; ++x) {
                    double value = 0;
                    switch (kind) {
                    case 0:
                        return LumaGrid();
                    case 1:
                        value = x < 6 ? 0.05 : 0.95;
                        break;
                    case 2:
                        value = x < 6 && y < 4 ? 0.0 : 1.0;
                        break;
                    case 3:
                        value = y < 4 ? 1.0 : 0.1;
                        break;
                    case 4: // the dark side goes round the screen
                        value = (step % 4 == 0          ? x < 6
                                        : step % 4 == 1 ? y < 3
                                        : step % 4 == 2 ? x > 9
                                                        : y > 5)
                            ? 0.0
                            : 1.0;
                        break;
                    default:
                        value = luma(random);
                    }
                    grid.values.append(value);
                }
            }
            return grid;
        };
        QList<Anchor> placed;
        QList<Anchor> recent;
        for (int step = 0; step < 60; ++step) {
            const LumaGrid grid = gridFor(step);
            const Anchor next = nextAnchor(recent, grid, crops);
            // Still picture-aware: as good as the best place it was allowed, near enough.
            double best = 1e9;
            for (int index = 0; index < kAnchorCount; ++index) {
                const auto candidate = static_cast<Anchor>(index);
                if (recent.mid(std::max<qsizetype>(0, recent.size() - kRecentPlaces))
                        .contains(candidate)
                    || (!recent.isEmpty()
                        && creditsAnchor(candidate) == creditsAnchor(recent.last())))
                    continue;
                best = std::min(best, placeScore(grid, crops, candidate));
            }
            QVERIFY(placeScore(grid, crops, next) <= best + kNearTie + 1e-9);
            // The credits move too.
            if (!recent.isEmpty())
                QVERIFY(creditsAnchor(next) != creditsAnchor(recent.last()));
            placed.append(next);
            recent.append(next);
            if (recent.size() > kAnchorCount)
                recent.removeFirst();
        }
        // Any six in a row are all different; any twelve (an hour of five-minute stays) visit at
        // least six places and none more than twice.
        for (qsizetype from = 0; from + 12 <= placed.size(); ++from) {
            const QList<Anchor> six = placed.mid(from, kRecentPlaces + 1);
            QCOMPARE(int(std::set<Anchor>(six.begin(), six.end()).size()), kRecentPlaces + 1);
            const QList<Anchor> twelve = placed.mid(from, 12);
            QVERIFY(std::set<Anchor>(twelve.begin(), twelve.end()).size() >= 6);
            for (int index = 0; index < kAnchorCount; ++index)
                QVERIFY(twelve.count(static_cast<Anchor>(index)) <= 2);
        }
    }

    void tintsCycleAndWhiteStaysWhite()
    {
        QCOMPARE(textTint(TextColor::White, 3), (Rgb { 1, 1, 1 }));
        QCOMPARE(textTint(TextColor::Dim, 0), textTint(TextColor::Dim, 5));
        QVERIFY(relativeLuminance(textTint(TextColor::Dim, 0)) < 0.4);
        QList<Rgb> tints;
        for (int step = 0; step < 6; ++step) {
            const Rgb tint = textTint(TextColor::Shifting, step);
            QVERIFY(!tints.contains(tint));
            tints.append(tint);
        }
        QCOMPARE(textTint(TextColor::Shifting, 6), tints.first());
        QCOMPARE(textTint(TextColor::Shifting, -1), tints.last());
        // A few brightness levels, not only hues.
        std::set<int> levels;
        for (const Rgb &tint : tints)
            levels.insert(int(relativeLuminance(tint) * 10));
        QVERIFY(levels.size() >= 3);
    }

    void contrastFollowsWcag()
    {
        QCOMPARE(relativeLuminance({ 1, 1, 1 }), 1.0);
        QCOMPARE(relativeLuminance({ 0, 0, 0 }), 0.0);
        QCOMPARE(contrastRatio(1.0, 0.0), 21.0);
        QCOMPARE(contrastRatio(0.0, 1.0), 21.0);
        QVERIFY(qAbs(encodedToLuminance(0.5) - 0.2140) < 1e-3);
    }

    void scrimKeepsTheTextReadableOverAnyPicture()
    {
        QList<Rgb> tints { textTint(TextColor::White, 0), textTint(TextColor::Dim, 0) };
        for (int step = 0; step < 6; ++step)
            tints.append(textTint(TextColor::Shifting, step));
        for (const Rgb &tint : tints) {
            for (int percent = 0; percent <= 100; percent += 5) {
                const double peak = percent / 100.0;
                const double scrim = scrimOpacity(tint, peak);
                QVERIFY(scrim >= 0.35 && scrim < 0.9);
                const double behind = encodedToLuminance(peak * (1 - scrim));
                QVERIFY2(contrastRatio(relativeLuminance(tint), behind) >= 4.5 - 1e-6,
                    qPrintable(u"peak %1"_s.arg(peak)));
                const Rgb faint { tint.r * 0.8, tint.g * 0.8, tint.b * 0.8 };
                QVERIFY(contrastRatio(relativeLuminance(faint), behind) >= 3.0 - 1e-6);
            }
        }
        // Over the dark the original shade is kept; text too dark for any scrim gets the most.
        QCOMPARE(scrimOpacity({ 1, 1, 1 }, 0.0), 0.35);
        QCOMPARE(scrimOpacity({ 0.1, 0.1, 0.1 }, 1.0), 0.9);
    }

    void settingsGiveTheParameters()
    {
        const OverlayParams standard = overlayParams(Settings());
        QVERIFY(standard.moving);
        QCOMPARE(standard.color, TextColor::Shifting);
        QCOMPARE(standard.relocateMs, qint64(300000));
        QCOMPARE(standard.intervalMs, qint64(45000));
        QCOMPARE(standard.hiddenShare, 0.0);
        QCOMPARE(standard.fadeMs, qint64(1500));
        QCOMPARE(standard.driftAmplitude, 24.0);

        const OverlayParams strong
            = overlayParams(with({ { u"burn_in_protection"_s, u"strong"_s } }));
        QCOMPARE(strong.color, TextColor::Dim);
        QCOMPARE(strong.relocateMs, qint64(120000));
        QCOMPARE(strong.hiddenShare, 0.25);
        QCOMPARE(strong.driftAmplitude, 48.0);

        const OverlayParams off = overlayParams(with({ { u"burn_in_protection"_s, u"off"_s } }));
        QVERIFY(!off.moving);
        QCOMPARE(off.fixed, Anchor::BottomRight);
        QCOMPARE(off.color, TextColor::White);
        QCOMPARE(off.driftAmplitude, 0.0);

        // Less movement keeps the protection: the blocks still move, as a cut, without drift.
        for (const QString &motion : { u"reduced"_s, u"none"_s }) {
            const OverlayParams still = overlayParams(with({ { u"motion"_s, motion } }));
            QVERIFY(still.moving);
            QCOMPARE(still.fadeMs, qint64(0));
            QCOMPARE(still.driftAmplitude, 0.0);
        }
        QCOMPARE(overlayParams(with({ { u"clock_position"_s, u"top"_s } })).fixed, Anchor::Top);
    }

    // The motion style moves the picture only: the text moves, drifts, fades and changes colour
    // the same way whether the picture travels or stands still.
    void theMotionStyleLeavesTheProtectionAlone()
    {
        const auto params = [](const QString &style, const QString &level) {
            return overlayParams(
                with({ { u"style"_s, style }, { u"burn_in_protection"_s, level } }));
        };
        for (const QString &level : { u"off"_s, u"standard"_s, u"strong"_s }) {
            const OverlayParams aerial = params(u"kenburns"_s, level);
            for (const QString &style : { u"pan"_s, u"crossfade"_s, u"still"_s, u"panorama"_s }) {
                const OverlayParams other = params(style, level);
                QCOMPARE(other.moving, aerial.moving);
                QCOMPARE(other.fixed, aerial.fixed);
                QCOMPARE(other.color, aerial.color);
                QCOMPARE(other.relocateMs, aerial.relocateMs);
                QCOMPARE(other.intervalMs, aerial.intervalMs);
                QCOMPARE(other.hiddenShare, aerial.hiddenShare);
                QCOMPARE(other.fadeMs, aerial.fadeMs);
                QCOMPARE(other.driftAmplitude, aerial.driftAmplitude);
            }
        }
    }

    void aMoveFadesOutPlacesAndFadesIn()
    {
        OverlayPlan plan;
        plan.configure(params(true, TextColor::Shifting, 1500), 0);
        QCOMPARE(plan.step(), 1);
        QCOMPARE(plan.anchor(), Anchor::BottomRight);
        QVERIFY(plan.shown());
        QCOMPARE(plan.nextDeadlineMs(), qint64(300000));
        const Rgb first = plan.tint();

        plan.relocate(10000);
        QVERIFY(!plan.shown());
        QCOMPARE(plan.nextDeadlineMs(), qint64(11600));
        plan.relocate(10500); // a second picture while fading changes nothing
        QCOMPARE(plan.nextDeadlineMs(), qint64(11600));
        plan.tick(11000);
        QVERIFY(!plan.shown());
        plan.tick(11600);
        QVERIFY(plan.shown());
        QCOMPARE(plan.step(), 2);
        QVERIFY(plan.anchor() != Anchor::BottomRight);
        QVERIFY(!(plan.tint() == first));
        QCOMPARE(plan.nextDeadlineMs(), qint64(311600));
        // Nothing due yet.
        plan.tick(200000);
        QVERIFY(plan.shown());
        QCOMPARE(plan.step(), 2);
    }

    void theyMoveAtLeastEveryFewMinutesWhateverTheInterval()
    {
        // An hour of a picture that never changes: the blocks still move every five minutes.
        OverlayPlan plan;
        OverlayParams p = params(true, TextColor::Shifting, 1500);
        p.intervalMs = 3600000;
        plan.configure(p, 0);
        qint64 now = 0;
        qint64 placedAt = 0;
        Anchor anchor = plan.anchor();
        int moves = 0;
        while (now < 3600000) {
            now = plan.nextDeadlineMs();
            plan.tick(now);
            if (plan.shown() && plan.anchor() != anchor) {
                QVERIFY(now - placedAt <= p.relocateMs + p.fadeMs + 100);
                anchor = plan.anchor();
                placedAt = now;
                ++moves;
            }
        }
        QVERIFY(moves >= 11);
    }

    void withoutFadeAMoveIsACut()
    {
        OverlayPlan plan;
        plan.configure(params(true, TextColor::White, 0), 0);
        plan.relocate(5000);
        QVERIFY(plan.shown());
        QCOMPARE(plan.step(), 2);
        QCOMPARE(plan.anchor(), Anchor::Left); // three steps on from the bottom right
        plan.tick(305000);
        QCOMPARE(plan.step(), 3);
    }

    void strongHidesTheBlocksForTheLastPartOfEachStay()
    {
        OverlayPlan plan;
        OverlayParams p = params(true, TextColor::Dim, 1500, 0.25);
        p.relocateMs = 120000;
        plan.configure(p, 0);
        QCOMPARE(plan.nextDeadlineMs(), qint64(33750)); // 3/4 of the 45 s picture
        plan.tick(33750);
        QVERIFY(!plan.shown());
        QCOMPARE(plan.nextDeadlineMs(), qint64(120000));
        // The next picture brings them back at once somewhere else: they are already out.
        plan.relocate(45000);
        QVERIFY(plan.shown());
        QCOMPARE(plan.step(), 2);
        // With pictures longer than the stay, the stay is what is cut short.
        p.intervalMs = 600000;
        plan.configure(p, 45000);
        QCOMPARE(plan.nextDeadlineMs(), qint64(45000 + 90000));
        // The longest stay still ends in a move.
        plan.tick(135000);
        QVERIFY(!plan.shown());
        plan.tick(165000);
        QVERIFY(plan.shown());
        QCOMPARE(plan.step(), 3);
    }

    void aFixedPlaceStays()
    {
        OverlayPlan plan;
        plan.configure(params(false, TextColor::White, 1500), 0);
        QCOMPARE(plan.anchor(), Anchor::Left);
        // White and fixed: a move changes nothing, so there is no fade at all.
        plan.relocate(1000);
        QVERIFY(plan.shown());
        QCOMPARE(plan.anchor(), Anchor::Left);
        // Shifting colours: it fades out and back in at the same place in another colour.
        plan.configure(params(false, TextColor::Shifting, 1500), 2000);
        const Rgb before = plan.tint();
        plan.relocate(3000);
        QVERIFY(!plan.shown());
        plan.tick(4600);
        QCOMPARE(plan.anchor(), Anchor::Left);
        QVERIFY(!(plan.tint() == before));
    }

    void newSettingsApplyAtOnceWhereTheyMustOnly()
    {
        OverlayPlan plan;
        plan.configure(params(true, TextColor::Shifting, 1500), 0);
        const int step = plan.step();
        // Still moving: nothing jumps.
        plan.configure(params(true, TextColor::White, 1500), 1000);
        QCOMPARE(plan.step(), step);
        // A fixed place: the blocks go there now.
        plan.configure(params(false, TextColor::White, 1500), 2000);
        QCOMPARE(plan.anchor(), Anchor::Left);
        QCOMPARE(plan.step(), step + 1);
        // Motion off while fading: the move completes as a cut.
        plan.configure(params(true, TextColor::Shifting, 1500), 3000);
        plan.relocate(4000);
        QVERIFY(!plan.shown());
        plan.configure(params(true, TextColor::Shifting, 0), 4500);
        QVERIFY(plan.shown());
        QCOMPARE(plan.params().fadeMs, qint64(0));
        // From a fixed place back to moving: the next place is another one.
        plan.configure(params(false, TextColor::White, 0), 5000);
        QCOMPARE(plan.anchor(), Anchor::Left);
        plan.configure(params(true, TextColor::White, 0), 6000);
        plan.relocate(7000);
        QVERIFY(plan.anchor() != Anchor::Left);
    }

    void scrimsFollowThePictureBehind()
    {
        OverlayPlan plan;
        plan.configure(params(false, TextColor::White, 0), 0);
        plan.setBackdrop(LumaGrid(), { });
        // Unknown: as if it were white.
        QCOMPARE(plan.clockScrim(), scrimOpacity({ 1, 1, 1 }, 1.0));
        // Left (the clock) dark, right (the credits) bright.
        plan.setBackdrop(split(10, 10, 5), { QRectF(0, 0, 1, 1) });
        QCOMPARE(plan.clockScrim(), 0.35);
        QVERIFY(plan.creditsScrim() > 0.5);
    }
};

QTEST_GUILESS_MAIN(TestBurnIn)
#include "test_burnin.moc"
