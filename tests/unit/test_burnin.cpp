#include "burnin.h"

#include <QTest>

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
            QCOMPARE(creditsAnchor(credits), clock);
            QVERIFY(!clockRegion(clock).intersects(creditsRegion(credits)));
            for (const QRectF &region : { clockRegion(clock), creditsRegion(credits) })
                QVERIFY(QRectF(0, 0, 1, 1).contains(region));
        }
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
        std::optional<Anchor> previous;
        std::set<Anchor> seen;
        for (int step = 0; step < kAnchorCount; ++step) {
            const Anchor next = nextAnchor(previous, LumaGrid(), { });
            QVERIFY(next != previous);
            seen.insert(next);
            previous = next;
        }
        QCOMPARE(int(seen.size()), kAnchorCount);
        QCOMPARE(nextAnchor(std::nullopt, LumaGrid(), { }), Anchor::BottomRight);
        // A picture that is the same everywhere changes nothing.
        const LumaGrid even { 2, 2, { 0.4, 0.4, 0.4, 0.4 } };
        QCOMPARE(nextAnchor(Anchor::BottomRight, even, { QRectF(0, 0, 1, 1) }),
            nextAnchor(Anchor::BottomRight, LumaGrid(), { }));
    }

    void theBlocksAvoidTheBrightSide()
    {
        // Dark on the left, bright on the right: the clock and the credits both stay left, and
        // alternate between the two places where both are over the dark side.
        const LumaGrid grid = split(20, 10, 9);
        const QList<QRectF> crops { QRectF(0, 0, 1, 1) };
        Anchor anchor = nextAnchor(std::nullopt, grid, crops);
        QCOMPARE(anchor, Anchor::BottomLeft);
        anchor = nextAnchor(anchor, grid, crops);
        QCOMPARE(anchor, Anchor::TopLeft);
        QCOMPARE(nextAnchor(anchor, grid, crops), Anchor::BottomLeft);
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
