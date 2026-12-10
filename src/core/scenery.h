// Motion scenery: the catalogue of footage (data/scenery.json), which copy of a scene to play on
// this screen, and how the footage sits on the screen (still, or a slow pan across it).
//
// The catalogue lists real files at Wikimedia Commons, each with its creator, its licence (one the
// licence allow-list accepts) and its renditions: the original and Commons' VP9 transcodes, with
// codec, pixel size and byte size as checked on the catalogue's `verified` date.
#pragma once

#include "motion.h"

#include <QByteArray>
#include <QList>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>

namespace ambient {

struct Rendition {
    QUrl url;
    QString codec; // vp9, vp8, av1, h264 or hevc
    QSize size;
    qint64 bytes = 0;
    int bitDepth = 8;
};

struct Scene {
    QString id; // [a-z0-9-]{1,64}
    QString title;
    QString place;
    QString kind; // shore, stream, waterfall
    QString creator;
    QString licence; // display name from the allow-list, such as "CC BY-SA 4.0"
    QUrl licenceUrl;
    QUrl sourceUrl; // the file's page, which credits it
    QUrl thumbnail;
    double duration = 0; // seconds
    double fps = 0;
    QList<Rendition> renditions;

    // "Creator · Licence · Wikimedia Commons", as photos are credited.
    QString attribution() const;
};

struct Catalogue {
    QString verified; // the date every entry was checked, YYYY-MM-DD
    QList<Scene> scenes;

    const Scene *find(const QString &id) const;
};

// Reads and checks a catalogue. Every URL must be on `origins` (so https in the shipped one), every
// licence on the allow-list, every number positive. A scene that fails a check makes the whole
// catalogue fail: it is shipped data, and a mistake must fail the tests, not hide an entry.
std::optional<Catalogue> parseCatalogue(
    const QByteArray &json, const QStringList &origins, QString *problem);

// The fastest stream Ambient asks a host for: Wikimedia's robot policy limits a client to
// 25 Mbit/s.
inline constexpr double kMaxStreamBitsPerSecond = 25e6;

// The tallest copy of each codec played: the ones televisions decode in hardware (VP9, H.264,
// HEVC) up to 2160 lines; AV1 and VP8, which many decode in software only, up to 1080.
int decodeLimit(const QString &codec, int bitDepth);

// The average bit rate of a rendition of a scene, in bit/s; 0 when unknown.
double bitRate(const Rendition &rendition, double duration);

// Which copy to play on a screen of `screen` physical pixels (empty: 1920x1080), at most
// `maxHeight` lines tall (0: no limit; the fallback lowers it when playback is not smooth):
// - only codecs within decodeLimit and copies at most kMaxStreamBitsPerSecond;
// - the shortest copy at least as tall as the screen, else the tallest there is;
// - between copies of one height: VP9, H.264, HEVC, AV1, VP8, then the smaller file.
// nullopt when no copy qualifies.
std::optional<Rendition> chooseRendition(const Scene &scene, QSize screen, int maxHeight = 0);

// How the footage sits in the view (logical pixels). The video item is width x height, centred
// vertically at y, and moves from x = fromX to x = toX and back over sweepMs each way (0: it stays
// at fromX).
struct ScenePan {
    double width = 0;
    double height = 0;
    double y = 0;
    double fromX = 0;
    double toX = 0;
    int sweepMs = 0;

    bool moving() const { return sweepMs > 0; }
};

// The share of the view's width the footage must reach past the view before it pans.
inline constexpr double kMinPanRoom = 0.02;
// The pan's speed: at most this share of the view's width per second.
inline constexpr double kPanSpeed = 0.01;
// The shortest sweep, so a small room is crossed slowly too.
inline constexpr int kMinSweepMs = 30000;
// How far footage sharper than the screen may be enlarged to make room for a pan.
inline constexpr double kMaxSceneZoom = 1.2;

// The rule: the footage covers the view (its height fills the view, or its width when it is
// narrower). With motion `full` it pans when it reaches past the view's sides by at least
// kMinPanRoom: footage wider than the view's shape always has that room; footage sharper than the
// screen (`screen`, physical pixels; empty: 1920x1080) gets it by being enlarged up to its own
// resolution, never past kMaxSceneZoom. `reduced` and `none` keep it still and
// centred. `video` is the footage's pixel size; empty gives a still view-sized item.
ScenePan planScenePan(QSize video, QSizeF view, QSize screen, Motion motion);

} // namespace ambient
