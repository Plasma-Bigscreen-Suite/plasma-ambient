#include "motion.h"
#include "testrandom.h"

#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

const QSizeF uhd(3840, 2160);

bool inside(const QRectF &outer, const QRectF &inner)
{
    constexpr double slack = 1e-9;
    return inner.left() >= outer.left() - slack && inner.top() >= outer.top() - slack
        && inner.right() <= outer.right() + slack && inner.bottom() <= outer.bottom() + slack;
}

bool withinPicture(const QRectF &crop)
{
    return inside(QRectF(0, 0, 1, 1), crop);
}

double aspect(const QRectF &crop, QSizeF image)
{
    return crop.width() * image.width() / (crop.height() * image.height());
}

QRectF lerp(const QRectF &a, const QRectF &b, double t)
{
    return QRectF(a.x() + (b.x() - a.x()) * t, a.y() + (b.y() - a.y()) * t,
        a.width() + (b.width() - a.width()) * t, a.height() + (b.height() - a.height()) * t);
}

} // namespace

class TestMotion : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void parsesNames()
    {
        QCOMPARE(parseStyle(u"pan"_s), Style::Pan);
        QCOMPARE(parseStyle(u"crossfade"_s), Style::Crossfade);
        QCOMPARE(parseStyle(u"still"_s), Style::Still);
        QCOMPARE(parseStyle(u"kenburns"_s), Style::KenBurns);
        QCOMPARE(parseStyle(u"panorama"_s), Style::Panorama);
        QCOMPARE(parseStyle(u"other"_s), Style::KenBurns);
        QCOMPARE(parseMotion(u"reduced"_s), Motion::Reduced);
        QCOMPARE(parseMotion(u"none"_s), Motion::None);
        QCOMPARE(parseMotion(u"full"_s), Motion::Full);
    }

    void everyPathKeepsTheViewAspectAndStaysInThePicture_data()
    {
        QTest::addColumn<QSizeF>("image");
        QTest::addColumn<int>("style");
        QTest::addColumn<int>("motion");
        const QList<QSizeF> images
            = { QSizeF(6000, 4000), QSizeF(3000, 4000), QSizeF(3840, 2160), QSizeF(8000, 2000) };
        for (const QSizeF &image : images) {
            for (int style = 0; style < 5; ++style) {
                for (int motion = 0; motion < 3; ++motion) {
                    QTest::addRow(
                        "%dx%d s%d m%d", int(image.width()), int(image.height()), style, motion)
                        << image << style << motion;
                }
            }
        }
    }

    void everyPathKeepsTheViewAspectAndStaysInThePicture()
    {
        QFETCH(QSizeF, image);
        QFETCH(int, style);
        QFETCH(int, motion);
        for (quint32 seed = 0; seed < 20; ++seed) {
            const MotionPath path = planMotion(image, uhd, { }, static_cast<Style>(style),
                static_cast<Motion>(motion), test::seeded(seed));
            QVERIFY(withinPicture(path.from));
            QVERIFY(withinPicture(path.to));
            QVERIFY(qAbs(aspect(path.from, image) - 16.0 / 9.0) < 1e-6);
            QVERIFY(qAbs(aspect(path.to, image) - 16.0 / 9.0) < 1e-6);
        }
    }

    void facesStayInsideTheWholeMove()
    {
        const QSizeF image(6000, 4000);
        const QList<QRectF> faces
            = { QRectF(0.70, 0.20, 0.08, 0.12), QRectF(0.82, 0.25, 0.07, 0.1) };
        QRectF all = faces[0].united(faces[1]);
        for (int style = 0; style < 4; ++style) {
            for (int motion = 0; motion < 3; ++motion) {
                for (quint32 seed = 0; seed < 40; ++seed) {
                    const MotionPath path = planMotion(image, uhd, faces, static_cast<Style>(style),
                        static_cast<Motion>(motion), test::seeded(seed));
                    for (double t = 0; t <= 1.0; t += 0.125)
                        QVERIFY(inside(lerp(path.from, path.to, t), all));
                }
            }
        }
    }

    void facesTooLargeForADeepZoomLimitTheZoom()
    {
        const QSizeF image(4000, 2250);
        const QList<QRectF> faces = { QRectF(0.05, 0.1, 0.9, 0.8) };
        const MotionPath path
            = planMotion(image, uhd, faces, Style::KenBurns, Motion::Full, test::seeded(1));
        QVERIFY(inside(path.from, faces[0]));
        QVERIFY(inside(path.to, faces[0]));
    }

    void facesWiderThanTheFrameAreCentred()
    {
        // A tall picture: the frame is the full width and a slice of the height, and the faces
        // are taller than that slice.
        const QSizeF image(2000, 4000);
        const QList<QRectF> faces = { QRectF(0.1, 0.2, 0.2, 0.6) };
        const MotionPath path
            = planMotion(image, uhd, faces, Style::Still, Motion::Full, test::seeded(1));
        QCOMPARE(path.from, path.to);
        QVERIFY(qAbs(path.from.center().y() - 0.5) < 1e-9);
    }

    void facesOutsideThePictureAreIgnored()
    {
        const MotionPath path = planMotion(QSizeF(6000, 4000), uhd, { QRectF(2, 2, 1, 1) },
            Style::Still, Motion::Full, test::seeded(1));
        QVERIFY(qAbs(path.from.center().x() - 0.5) < 1e-9);
        QVERIFY(qAbs(path.from.center().y() - 0.5) < 1e-9);
    }

    void zeroSizedFacesDoNotLimitTheZoom()
    {
        const MotionPath path = planMotion(QSizeF(3840, 2160), uhd, { QRectF(0.5, 0.5, 0, 0.1) },
            Style::KenBurns, Motion::Full, test::fixed(0));
        QVERIFY(path.from.width() < 1.0 || path.to.width() < 1.0);
    }

    void stillStylesAndNoMotionDoNotMove()
    {
        for (const Style style : { Style::Crossfade, Style::Still }) {
            const MotionPath path
                = planMotion(QSizeF(6000, 4000), uhd, { }, style, Motion::Full, test::seeded(4));
            QCOMPARE(path.from, path.to);
        }
        const MotionPath none = planMotion(
            QSizeF(6000, 4000), uhd, { }, Style::KenBurns, Motion::None, test::seeded(4));
        QCOMPARE(none.from, none.to);
        // A 3:2 picture on a 16:9 view: the full width, centred vertically.
        QCOMPARE(none.from.width(), 1.0);
        QVERIFY(qAbs(none.from.center().y() - 0.5) < 1e-9);
    }

    void aerialDriftsDiagonallyWithAGentleZoom()
    {
        const QSizeF image(3840, 2160);
        // Zoom in, from the top left towards the bottom right.
        const MotionPath in = planMotion(
            image, uhd, { }, Style::KenBurns, Motion::Full, test::sequence({ 0, 0, 0 }));
        QVERIFY(in.to.width() < in.from.width());
        QVERIFY(in.to.center().x() > in.from.center().x());
        QVERIFY(in.to.center().y() > in.from.center().y());
        QVERIFY(qAbs(in.to.width() - 1.0 / 1.16) < 1e-9);
        QVERIFY(qAbs(in.from.width() - 1.0 / 1.096) < 1e-9);
        // The frame is always smaller than the picture: there is room to move from the start.
        QVERIFY(in.from.width() < 1.0);
        // Zoom out, from the bottom right towards the top left.
        const MotionPath out = planMotion(
            image, uhd, { }, Style::KenBurns, Motion::Full, test::sequence({ 1, 1, 1 }));
        QVERIFY(out.to.width() > out.from.width());
        QVERIFY(out.to.center().x() < out.from.center().x());
        QVERIFY(out.to.center().y() < out.from.center().y());
        // Reduced: a shallower zoom and a shorter way.
        const MotionPath reduced = planMotion(
            image, uhd, { }, Style::KenBurns, Motion::Reduced, test::sequence({ 0, 0, 0 }));
        QVERIFY(reduced.to.width() > in.to.width());
        QVERIFY(reduced.to.center().x() - reduced.from.center().x()
            < in.to.center().x() - in.from.center().x());
    }

    void aerialTravelsAlongPanoramasEndToEnd()
    {
        // A panorama: sideways at zoom 1, from one end to the other.
        const QSizeF wide(8000, 2000);
        const MotionPath right
            = planMotion(wide, uhd, { }, Style::KenBurns, Motion::Full, test::sequence({ 0 }));
        QCOMPARE(right.from.x(), 0.0);
        QVERIFY(qAbs(right.to.right() - 1.0) < 1e-9);
        QCOMPARE(right.from.y(), right.to.y());
        QCOMPARE(right.from.height(), 1.0);
        const MotionPath left
            = planMotion(wide, uhd, { }, Style::KenBurns, Motion::Full, test::sequence({ 1 }));
        QVERIFY(left.from.x() > left.to.x());
        // A tall picture travels from top to bottom (or back), the whole width shown.
        const MotionPath tall = planMotion(
            QSizeF(2000, 5000), uhd, { }, Style::KenBurns, Motion::Full, test::sequence({ 0 }));
        QCOMPARE(tall.from.y(), 0.0);
        QVERIFY(qAbs(tall.to.bottom() - 1.0) < 1e-9);
        QCOMPARE(tall.from.width(), 1.0);
        QCOMPARE(tall.from.x(), tall.to.x());
    }

    void panoramaIsWideAgainstTheView_data()
    {
        QTest::addColumn<QSizeF>("image");
        QTest::addColumn<QSizeF>("view");
        QTest::addColumn<bool>("panorama");
        // 16:9 / 0.6 = 2.963: the edge in pixels.
        QTest::newRow("3:1") << QSizeF(3000, 1000) << uhd << true;
        QTest::newRow("2.97:1") << QSizeF(2970, 1000) << uhd << true;
        QTest::newRow("2.95:1") << QSizeF(2950, 1000) << uhd << false;
        QTest::newRow("2:1") << QSizeF(3840, 1918) << uhd << false;
        QTest::newRow("16:9") << QSizeF(3840, 2160) << uhd << false;
        QTest::newRow("11000x2160") << QSizeF(11000, 2160) << uhd << true;
        // Tall pictures are no panoramas, however tall.
        QTest::newRow("1:4 portrait") << QSizeF(1000, 4000) << uhd << false;
        // On a 4:3 screen the edge is 2.22:1; on a portrait screen a 16:9 picture is one.
        QTest::newRow("2.5:1 on 4:3") << QSizeF(2500, 1000) << QSizeF(1600, 1200) << true;
        QTest::newRow("16:9 on 9:16") << QSizeF(1920, 1080) << QSizeF(1080, 1920) << true;
        QTest::newRow("no size") << QSizeF() << uhd << false;
        QTest::newRow("no view") << QSizeF(3000, 1000) << QSizeF() << false;
    }

    void panoramaIsWideAgainstTheView()
    {
        QFETCH(QSizeF, image);
        QFETCH(QSizeF, view);
        QFETCH(bool, panorama);
        QCOMPARE(isPanorama(image, view), panorama);
        // The aerial travel goes sideways along exactly these.
        if (!image.isEmpty() && !view.isEmpty()) {
            const MotionPath path = planMotion(
                image, view, { }, Style::KenBurns, Motion::Full, test::sequence({ 0, 0, 0 }));
            const bool sideways = path.from.height() == 1.0 && path.to.height() == 1.0
                && path.from.width() == path.to.width() && path.from.x() != path.to.x();
            QCOMPARE(sideways, panorama);
        }
    }

    // "Pan panoramas only": a panorama travels exactly as in aerial; every other picture stands
    // exactly as in Still.
    void panoramaStylePansPanoramasOnly()
    {
        for (const QSizeF &image : { QSizeF(8000, 2000), QSizeF(11000, 2160) }) {
            for (const double seconds : { 5.0, 45.0, 600.0 }) {
                const MotionPath aerial = planMotion(
                    image, uhd, { }, Style::KenBurns, Motion::Full, test::sequence({ 1 }), seconds);
                const MotionPath panorama = planMotion(
                    image, uhd, { }, Style::Panorama, Motion::Full, test::sequence({ 1 }), seconds);
                QCOMPARE(panorama.from, aerial.from);
                QCOMPARE(panorama.to, aerial.to);
                QVERIFY(panorama.from != panorama.to);
            }
        }
        const QList<QRectF> faces { QRectF(0.1, 0.2, 0.1, 0.1) };
        for (const QSizeF &image :
            { QSizeF(6000, 4000), QSizeF(3840, 2160), QSizeF(2000, 5000), QSizeF(3840, 1918) }) {
            const MotionPath still
                = planMotion(image, uhd, faces, Style::Still, Motion::Full, test::seeded(3), 45);
            const MotionPath panorama
                = planMotion(image, uhd, faces, Style::Panorama, Motion::Full, test::seeded(3), 45);
            QCOMPARE(panorama.from, still.from);
            QCOMPARE(panorama.to, panorama.from);
        }
        // Reduced motion travels less; none stands still.
        const MotionPath reduced = planMotion(QSizeF(8000, 2000), uhd, { }, Style::Panorama,
            Motion::Reduced, test::sequence({ 0 }), 600);
        QVERIFY(reduced.from != reduced.to);
        const MotionPath none = planMotion(QSizeF(8000, 2000), uhd, { }, Style::Panorama,
            Motion::None, test::sequence({ 0 }), 600);
        QCOMPARE(none.from, none.to);
    }

    void aerialNeverRacesOnShortIntervals()
    {
        // 40 pixels a second at 1080p, 80 at 2160p: a 5 s picture travels at most 400 pixels.
        const QSizeF wide(8000, 2000);
        const MotionPath brief
            = planMotion(wide, uhd, { }, Style::KenBurns, Motion::Full, test::sequence({ 0 }), 5);
        const double pixels = (brief.to.x() - brief.from.x()) / brief.from.width() * uhd.width();
        QVERIFY(pixels > 0);
        QVERIFY(pixels <= 400 + 1e-6);
        // A long picture uses the whole way.
        const MotionPath slow
            = planMotion(wide, uhd, { }, Style::KenBurns, Motion::Full, test::sequence({ 0 }), 600);
        QCOMPARE(slow.from.x(), 0.0);
        // The diagonal drift is held back the same way.
        const auto across = [](double seconds) {
            const MotionPath drift = planMotion(QSizeF(3840, 2160), uhd, { }, Style::KenBurns,
                Motion::Full, test::sequence({ 0, 0, 0 }), seconds);
            return drift.to.center().x() - drift.from.center().x();
        };
        QVERIFY(across(2) > 0);
        QVERIFY(across(2) < across(600) / 2);
        QCOMPARE(across(600), across(0));
    }

    void panGoesAlongTheAxisWithRoom()
    {
        // Wide picture: sideways, from one edge towards the other.
        const MotionPath wide = planMotion(
            QSizeF(8000, 2000), uhd, { }, Style::Pan, Motion::Full, test::sequence({ 0, 0 }));
        QVERIFY(wide.from.x() < wide.to.x());
        QCOMPARE(wide.from.y(), wide.to.y());
        // Tall picture: up or down.
        const MotionPath tall = planMotion(
            QSizeF(2000, 4000), uhd, { }, Style::Pan, Motion::Full, test::sequence({ 1, 0 }));
        QVERIFY(tall.from.y() > tall.to.y());
        QCOMPARE(tall.from.x(), tall.to.x());
        // Same shape as the view: the zoom makes room, and the pan goes sideways.
        const MotionPath same
            = planMotion(uhd, uhd, { }, Style::Pan, Motion::Reduced, test::sequence({ 0, 0 }));
        QVERIFY(same.from.x() < same.to.x());
    }

    void everyMomentOfEveryMoveCoversTheView()
    {
        // The picture item, laid out by itemTransform and moved linearly from one transform to
        // the other (as the animators do), covers the whole view at every moment: for very
        // wide, very tall, square, tiny and huge pictures, on landscape and portrait views of
        // the logical sizes 4K televisions get at 100 % to 300 %.
        const QList<QSizeF> images { QSizeF(6000, 1000), QSizeF(12000, 1000), QSizeF(500, 2000),
            QSizeF(160, 90), QSizeF(90, 160), QSizeF(1000, 1000), QSizeF(3000, 2000),
            QSizeF(3840, 2160), QSizeF(40000, 4000), QSizeF(1, 1) };
        const QList<QSizeF> views { QSizeF(3840, 2160), QSizeF(2560, 1440), QSizeF(1707, 960),
            QSizeF(1280, 720), QSizeF(1920, 1080), QSizeF(960, 1707), QSizeF(1024, 768) };
        for (const QSizeF &image : images) {
            for (const QSizeF &view : views) {
                for (int style = 0; style < 5; ++style) {
                    for (int motion = 0; motion < 3; ++motion) {
                        for (quint32 seed = 0; seed < 4; ++seed) {
                            const MotionPath path
                                = planMotion(image, view, { }, static_cast<Style>(style),
                                    static_cast<Motion>(motion), test::seeded(seed), seed * 20.0);
                            const ItemTransform a = itemTransform(path.from, image, view);
                            const ItemTransform b = itemTransform(path.to, image, view);
                            for (double t = 0; t <= 1.0001; t += 0.125) {
                                const double scale = a.scale + (b.scale - a.scale) * t;
                                const double x = a.x + (b.x - a.x) * t;
                                const double y = a.y + (b.y - a.y) * t;
                                const QString where
                                    = u"%1x%2 on %3x%4 s%5 m%6 t%7"_s.arg(image.width())
                                          .arg(image.height())
                                          .arg(view.width())
                                          .arg(view.height())
                                          .arg(style)
                                          .arg(motion)
                                          .arg(t);
                                QVERIFY2(x <= 1e-6 && y <= 1e-6, qPrintable(where));
                                QVERIFY2(
                                    x + scale * a.width >= view.width() - 1e-6, qPrintable(where));
                                QVERIFY2(y + scale * a.height >= view.height() - 1e-6,
                                    qPrintable(where));
                            }
                            // Part of the way along, as after a resize, it is the same path.
                            const QRectF middle = cropAt(path, 0.5);
                            QVERIFY(qAbs(middle.center().x()
                                        - (path.from.center().x() + path.to.center().x()) / 2)
                                < 1e-9);
                        }
                    }
                }
            }
        }
    }

    void decodeSizeFollowsTheDevicePixelRatio()
    {
        const QSizeF view(1707, 960);
        for (const double ratio : { 1.0, 1.5, 2.25, 3.0 }) {
            for (const QSizeF &image : { QSizeF(6000, 1000), QSizeF(500, 2000), QSizeF(160, 90),
                     QSizeF(3840, 2160), QSizeF(40000, 4000), QSizeF() }) {
                const MotionPath path = planMotion(
                    image, view, { }, Style::KenBurns, Motion::Full, test::seeded(1), 45);
                const ItemTransform a = itemTransform(path.from, image, view);
                const ItemTransform b = itemTransform(path.to, image, view);
                const QSizeF size = decodeSize(a, b, image, ratio);
                const QString where
                    = u"%1x%2 at %3"_s.arg(image.width()).arg(image.height()).arg(ratio);
                // Never more device pixels than a texture may have, nor than the picture has.
                QVERIFY2(std::max(size.width(), size.height()) * ratio <= kMaxTextureSide + 1e-6,
                    qPrintable(where));
                if (!image.isEmpty()) {
                    QVERIFY2(size.width() * ratio <= image.width() + 1e-6, qPrintable(where));
                    // The picture's shape is kept.
                    QVERIFY2(qAbs(size.width() / size.height() - image.width() / image.height())
                            < 0.01 * image.width() / image.height(),
                        qPrintable(where));
                }
                QVERIFY(size.width() >= 1 && size.height() >= 1);
            }
        }
        // Enough for the deepest zoom when nothing limits it: a 4K picture on a 1707x960 view at
        // 2.25 is decoded at its full 3840 pixels.
        const ItemTransform full
            = itemTransform(QRectF(0, 0, 1, 1), QSizeF(3840, 2160), QSizeF(1707, 960));
        QVERIFY(qAbs(decodeSize(full, full, QSizeF(3840, 2160), 2.25).width() * 2.25 - 3840) < 1);
        // An 8192-pixel cap at 2.25 is 3641 logical pixels.
        const ItemTransform wide
            = itemTransform(QRectF(0, 0, 0.25, 1), QSizeF(40000, 2500), QSizeF(1707, 960));
        QVERIFY(qAbs(decodeSize(wide, wide, QSizeF(40000, 2500), 2.25).width() - 8192 / 2.25) < 1);
        // A ratio that is not known counts as 1.
        QCOMPARE(decodeSize(full, full, QSizeF(), 0), decodeSize(full, full, QSizeF(), 1));
    }

    void emptySizesGiveTheWholePicture()
    {
        const MotionPath path
            = planMotion(QSizeF(), uhd, { }, Style::KenBurns, Motion::Full, test::seeded(1));
        QCOMPARE(path.from, QRectF(0, 0, 1, 1));
        QCOMPARE(planMotion(uhd, QSizeF(0, 0), { }, Style::Pan, Motion::Full, test::seeded(1)).to,
            QRectF(0, 0, 1, 1));
    }

    void transformMapsTheCropOntoTheView()
    {
        const QSizeF image(6000, 4000);
        const QSizeF view(1920, 1080);
        const QRectF crop(0.25, 0.1, 0.5, 0.5 * (1080.0 / 1920.0) * (6000.0 / 4000.0));
        const ItemTransform t = itemTransform(crop, image, view);
        QCOMPARE(t.width, 1920.0);
        QCOMPARE(t.height, 1280.0);
        // The crop's corners land on the view's corners.
        QVERIFY(qAbs(t.x + t.scale * crop.left() * t.width) < 1e-9);
        QVERIFY(qAbs(t.x + t.scale * crop.right() * t.width - view.width()) < 1e-6);
        QVERIFY(qAbs(t.y + t.scale * crop.bottom() * t.height - view.height()) < 1e-6);
        const ItemTransform unknown = itemTransform(QRectF(0, 0, 1, 1), QSizeF(), view);
        QCOMPARE(unknown.scale, 1.0);
        QCOMPARE(unknown.height, 1080.0);
    }
};

QTEST_GUILESS_MAIN(TestMotion)
#include "test_motion.moc"
