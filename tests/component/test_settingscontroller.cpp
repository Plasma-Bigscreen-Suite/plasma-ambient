#include "bridgeclient.h"
#include "controller.h"
#include "fakebridge.h"
#include "fakeclock.h"
#include "fakehttp.h"
#include "fakeimmich.h"
#include "fakesystemd.h"
#include "httpclient.h"
#include "immichclient.h"
#include "motionscenery.h"
#include "offlinestore.h"
#include "rangedfile.h"
#include "scenethumbnails.h"
#include "settingscontroller.h"
#include "settingsstore.h"
#include "settingswindow.h"
#include "streamrelay.h"
#include "stubhome.h"
#include "testrandom.h"
#include "updates.h"
#include "viewbridge.h"

#include <QAccessible>
#include <QBuffer>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaProperty>
#include <QPainter>
#include <QQuickItem>
#include <QQuickView>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <tuple>

using namespace ambient;
using namespace Qt::StringLiterals;
using fake::FakeImmich;

namespace {

// tests/fixtures/scenery/tiny.webm: 3 s of ffmpeg's testsrc2 pattern, 320x180, VP9, made with
// ffmpeg for these tests.
QByteArray tinyFootage()
{
    QFile file(QStringLiteral(AMBIENT_FIXTURES "/scenery/tiny.webm"));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QJsonObject sceneJson(const fake::FakeHttp &host, const QString &id, const QJsonArray &copies)
{
    return { { u"id"_s, id }, { u"title"_s, u"The "_s + id }, { u"place"_s, u"Somewhere"_s },
        { u"kind"_s, u"stream"_s }, { u"creator"_s, u"Someone"_s }, { u"licence"_s, u"CC0"_s },
        { u"licence_url"_s, u"https://creativecommons.org/publicdomain/zero/1.0/"_s },
        { u"source_url"_s, u"https://commons.wikimedia.org/wiki/File:"_s + id + u".webm"_s },
        { u"thumbnail"_s, host.url(u"/thumb/"_s + id + u".jpg"_s).toString() },
        { u"duration"_s, 3.0 }, { u"fps"_s, 10.0 }, { u"renditions"_s, copies } };
}

QByteArray thumbnailJpeg()
{
    QImage image(64, 36, QImage::Format_RGB32);
    image.fill(Qt::darkGreen);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPG");
    return data;
}

// Two scenes that play here (the tiny footage) and one whose only copy no television decodes.
Catalogue sceneryCatalogue(const fake::FakeHttp &host)
{
    const qint64 bytes = tinyFootage().size();
    const auto copy = [&](const QString &path, int height, const QString &codec) {
        return QJsonObject { { u"url"_s, host.url(path).toString() }, { u"codec"_s, codec },
            { u"width"_s, height * 16 / 9 }, { u"height"_s, height },
            { u"bytes"_s, double(bytes) } };
    };
    const QJsonArray scenes { sceneJson(host, u"brook"_s, { copy(u"/tiny.webm"_s, 180, u"vp9"_s) }),
        sceneJson(host, u"falls"_s, { copy(u"/tiny.webm"_s, 180, u"vp9"_s) }),
        sceneJson(host, u"huge"_s, { copy(u"/huge.webm"_s, 4320, u"av1"_s) }) };
    QString problem;
    return *parseCatalogue(
        QJsonDocument(QJsonObject { { u"format"_s, 1 }, { u"verified"_s, u"2026-12-09"_s },
                          { u"scenes"_s, scenes } })
            .toJson(),
        { host.origin() }, &problem);
}

struct Fixture {
    explicit Fixture(const QString &directory = QString())
        : store(directory.isEmpty() ? temp.filePath(u"config"_s) : directory),
          controller(store, u"1.0.0"_s), model(controller, store, immich, updates, hooks())
    {
    }

    SettingsHooks hooks()
    {
        return { [this](const Secrets &secrets) {
                    applied.append(secrets);
                    QString problem;
                    immich.setServer(
                        normaliseServerUrl(secrets.immichUrl, &problem), secrets.immichApiKey);
                },
            [this] { return bytes; }, [this] { ++cleared; }, [this] { return screen; }, &scenery,
            &thumbnails };
    }

    // Puts the cursor on the row of `key` and returns the row.
    QVariantMap at(const QString &key)
    {
        model.locate(key);
        return model.rows().at(model.row()).toMap();
    }
    QString value(const QString &key) { return at(key).value(u"value"_s).toString(); }
    QString status(int cell) const
    {
        return model.status().at(cell).toMap().value(u"value"_s).toString();
    }
    bool press(int key, bool held = false) { return model.key(key, held); }
    QStringList labels() const
    {
        QStringList labels;
        for (const QVariant &item : model.items())
            labels.append(item.toMap().value(u"label"_s).toString());
        return labels;
    }
    // Moves to the item labelled `label` with Up and Down, and presses OK.
    void choose(const QString &label)
    {
        const int target = int(labels().indexOf(label));
        QVERIFY2(target >= 0, qPrintable(u"no item "_s + label));
        while (model.item() < target)
            press(Qt::Key_Down);
        while (model.item() > target)
            press(Qt::Key_Up);
        press(Qt::Key_Return);
    }
    void setUp(const FakeImmich &server, const QString &key)
    {
        at(u"immich_server"_s);
        press(Qt::Key_Return);
        QVERIFY(model.submitText(server.base().toString()));
        at(u"immich_key"_s);
        press(Qt::Key_Return);
        QVERIFY(model.submitText(key));
    }
    // Waits until the controller is no longer busy.
    void settle()
    {
        QVERIFY(QTest::qWaitFor([this] { return !model.busy(); }, 5000));
    }

    QTemporaryDir temp;
    SettingsStore store;
    Controller controller;
    HttpClient http;
    ImmichClient immich { http, ambient::test::seeded(1) };
    QList<Secrets> applied;
    qint64 bytes = 0;
    int cleared = 0;
    QSize screen;
    // The user's systemd, with the update timer on.
    fake::FakeSystemd systemd;
    bool systemdUp = systemd.publish();
    Updates updates { QDBusConnection::sessionBus(), QDBusConnection(QString()), temp.path(),
        u"0.2.0"_s };
    // Motion scenery, from a local host: the footage, its thumbnails.
    fake::FakeHttp host;
    bool served = [this] {
        host.setHandler(fake::rangedFile("/tiny.webm", tinyFootage()));
        host.route(u"/thumb/brook.jpg"_s, { 200, thumbnailJpeg() });
        return true;
    }();
    fake::FakeClock clock;
    ViewBridge bridge { clock, ambient::test::fixed(0.5) };
    Catalogue catalogue = sceneryCatalogue(host);
    StreamRelay relay { { host.origin() }, 4e9 };
    OfflineStore offline { temp.filePath(u"offline-scenery"_s), clock, { host.origin() }, 4e9 };
    MotionScenery scenery { catalogue, relay, offline, bridge, controller, clock };
    SceneThumbnails thumbnails { http, catalogue };
    SettingsController model;
};

QStringList keysOf(const QVariantList &list, const char *field = "key")
{
    QStringList keys;
    for (const QVariant &item : list)
        keys.append(item.toMap().value(QString::fromLatin1(field)).toString());
    return keys;
}

void typeText(QWindow *window, const QString &text)
{
    for (const QChar c : text)
        QTest::keyClick(window, c.toLatin1());
}

// Text as the on-screen keyboard sends it: committed by the input method.
void commit(QQuickItem *field, const QString &text)
{
    QInputMethodEvent event;
    event.setCommitString(text);
    QCoreApplication::sendEvent(field, &event);
}

// The part of a 1920x1080 window plasma-keyboard covers (30 % of the screen's height, 3:1, with
// its padding), as KWin reports it to the window; there is no input method offscreen.
const QRectF kKeyboard(474, 712, 972, 368);

// Kept when AMBIENT_SCREENSHOTS names a directory; `keyboard` is drawn where the on-screen keyboard
// would be. `size` is the window's size in logical pixels.
void keep(SettingsWindow &window, const QString &name, const QRectF &keyboard = QRectF(),
    QSize size = QSize(1920, 1080))
{
    const QString directory = qEnvironmentVariable("AMBIENT_SCREENSHOTS");
    if (directory.isEmpty())
        return;
    window.window()->showNormal();
    window.window()->setGeometry(QRect(QPoint(0, 0), size));
    QTest::qWait(400);
    QImage image = qobject_cast<QQuickView *>(window.window())->grabWindow();
    if (!keyboard.isEmpty()) {
        QPainter painter(&image);
        painter.fillRect(keyboard, QColor(0x3a, 0x40, 0x4c));
        painter.setPen(Qt::white);
        QFont font = painter.font();
        font.setPixelSize(32);
        painter.setFont(font);
        painter.drawText(keyboard, Qt::AlignCenter, u"On-screen keyboard (simulated)"_s);
    }
    QVERIFY(image.save(directory + u"/walk-"_s + name + u".png"_s));
}

} // namespace

class TestSettingsController : public QObject {
    Q_OBJECT
private:
    void updateCard(bool built, const QString &result, int overscan)
    {
        Fixture f;
        f.controller.execute(
            QJsonDocument(QJsonObject { { u"id"_s, u"m"_s }, { u"command"_s, u"configure"_s },
                              { u"motion"_s, u"none"_s }, { u"overscan"_s, overscan } })
                .toJson(QJsonDocument::Compact));
        QCOMPARE(f.model.overscan(), overscan / 100.0);
        fake::writeFile(f.temp.filePath(u"update-state.json"_s),
            updateRecordToJson({ u"2026-12-06T04:51:00Z"_s, result, { }, { } }));
        if (built)
            fake::writeFile(
                f.temp.filePath(u"releases/0.2.0/share/plasma-ambient/BUILT_HERE"_s), "why\n");
        SettingsWindow window(f.controller, f.store, f.immich, f.updates, f.hooks());
        QVERIFY(window.open());
        auto *view = qobject_cast<QQuickView *>(window.window());
        view->showNormal();
        view->setGeometry(0, 0, 1920, 1080);
        QVERIFY(QTest::qWaitForWindowExposed(view));
        QTRY_COMPARE(f.updates.state(), Updates::State::On);
        QVERIFY(window.model()->locate(u"update_now"_s));
        QTest::qWait(50);
        keep(window,
            u"update-card-%1-%2"_s.arg(QLatin1String(QTest::currentDataTag())).arg(overscan));
        QQuickItem *root = view->rootObject();
        auto *card = root->findChild<QQuickItem *>(u"settingsUpdateInfo"_s);
        auto *hint = root->findChild<QQuickItem *>(u"settingsHint"_s);
        QVERIFY(card && card->isVisible() && hint);
        QStringList texts;
        int cut = 0;
        QList<QQuickItem *> items = card->childItems();
        for (qsizetype i = 0; i < items.size(); ++i) {
            items.append(items.at(i)->childItems());
            texts.append(items.at(i)->property("text").toString());
            cut += items.at(i)->property("truncated").toBool() ? 1 : 0;
        }
        QVERIFY(built || cut == 0);
        QVERIFY(cut <= 1);
        QVERIFY(texts.contains(built ? u"0.2.0, built here"_s : u"0.2.0"_s));
        QCOMPARE(texts.filter(result).size(), 1);
        const qreal bottom = card->mapRectToItem(root, card->boundingRect()).bottom();
        const qreal limit = hint->mapRectToItem(root, hint->boundingRect()).top();
        QVERIFY2(bottom <= limit, qPrintable(u"%1 > %2"_s.arg(bottom).arg(limit)));
    }

private Q_SLOTS:
    void sectionsHoldEveryRow()
    {
        Fixture f;
        QCOMPARE(keysOf(f.model.sections(), "title"),
            (QStringList {
                u"General"_s, u"Pictures"_s, u"On screen"_s, u"Immich"_s, u"Advanced"_s }));
        QCOMPARE(f.model.sections().at(0).toMap().value(u"icon"_s).toString(),
            u"preferences-desktop-screensaver"_s);
        // The window opens on the first section.
        QCOMPARE(f.model.page(), u"sections"_s);
        QCOMPARE(f.model.section(), 0);
        const QList<QStringList> expected {
            { u"preview"_s, u"enabled"_s, u"idle_timeout"_s, u"idle_source"_s,
                u"paused_video_timeout"_s },
            { u"source"_s, u"scenery"_s, u"scene"_s, u"collection"_s, u"min_resolution"_s,
                u"picture_shape"_s, u"style"_s, u"interval"_s },
            { u"show_clock"_s, u"show_date"_s, u"show_music"_s, u"motion"_s, u"overscan"_s,
                u"burn_in_protection"_s, u"clock_position"_s, u"text_color"_s,
                u"relocate_minutes"_s },
            { u"immich_server"_s, u"immich_key"_s, u"test_connection"_s, u"albums"_s, u"people"_s,
                u"people_match"_s, u"tags"_s, u"favorites"_s, u"taken_after"_s, u"taken_before"_s,
                u"media"_s, u"expose_photo_details"_s, u"forget_immich"_s },
            { u"auto_update"_s, u"update_now"_s, u"cache_limit_mb"_s, u"music_players"_s,
                u"ignored_inhibitors"_s, u"clear_cache"_s, u"reset_all"_s },
        };
        QSignalSpy focus(&f.model, &SettingsController::focusChanged);
        QStringList every;
        for (int i = 0; i < expected.size(); ++i) {
            QCOMPARE(f.model.section(), i);
            QCOMPARE(keysOf(f.model.rows()), expected[i]);
            every += expected[i];
            QVERIFY(f.press(Qt::Key_Down));
        }
        QCOMPARE(f.model.section(), 4); // Down at the end stays
        for (int i = 0; i < 6; ++i)
            f.press(Qt::Key_Up);
        QCOMPARE(f.model.section(), 0);
        QVERIFY(focus.size() >= 11);
        // Every key of the settings is a row: nothing is only in the file.
        for (const KeySpec &spec : settingKeys())
            QVERIFY2(every.contains(QString::fromLatin1(spec.name)), spec.name);
        QVERIFY(!f.model.locate(u"nothing"_s));
        // Keys the window does not use are left alone, on every page.
        QVERIFY(!f.press(Qt::Key_A));
        QVERIFY(!f.press(Qt::Key_Left));
        QVERIFY(f.press(Qt::Key_Right));
        QCOMPARE(f.model.page(), u"rows"_s);
        QCOMPARE(f.model.row(), 0);
        QVERIFY(!f.press(Qt::Key_A));
        f.at(u"style"_s);
        f.press(Qt::Key_Return);
        QVERIFY(!f.press(Qt::Key_A));
        QVERIFY(!f.press(Qt::Key_Left));
        // OK opens the rows too; Back goes up a level.
        f.press(Qt::Key_Escape);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model.page(), u"sections"_s);
        QCOMPARE(f.model.section(), 1);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"rows"_s);
        QCOMPARE(f.model.row(), 0);
        f.press(Qt::Key_Back);
        QSignalSpy close(&f.model, &SettingsController::closeRequested);
        f.press(Qt::Key_Back);
        QCOMPARE(close.size(), 1);
    }

    void rowsReflectSettings()
    {
        Fixture f;
        QCOMPARE(f.value(u"enabled"_s), u"On"_s);
        QCOMPARE(f.value(u"source"_s), u"Scenic collections"_s);
        QCOMPARE(f.value(u"collection"_s), u"Everything"_s);
        QCOMPARE(f.value(u"style"_s), u"Aerial"_s);
        QCOMPARE(f.value(u"interval"_s), u"45 s"_s);
        QCOMPARE(f.value(u"idle_timeout"_s), u"5 min"_s);
        QCOMPARE(f.value(u"idle_source"_s), u"Respected"_s);
        QCOMPARE(f.value(u"paused_video_timeout"_s), u"5 min"_s);
        QCOMPARE(f.value(u"motion"_s), u"Full"_s);
        QCOMPARE(f.value(u"overscan"_s), u"5 %"_s);
        QCOMPARE(f.value(u"cache_limit_mb"_s), u"1 GB"_s);
        QCOMPARE(f.value(u"immich_server"_s), u"Not set"_s);
        QCOMPARE(f.value(u"immich_key"_s), u"Not set"_s);
        QCOMPARE(f.value(u"test_connection"_s), QString());
        QCOMPARE(f.value(u"albums"_s), u"All"_s);
        QCOMPARE(f.value(u"people"_s), u"Anyone"_s);
        QCOMPARE(f.value(u"tags"_s), u"Any"_s);
        QCOMPARE(f.value(u"people_match"_s), u"Any of them"_s);
        QCOMPARE(f.value(u"favorites"_s), u"Off"_s);
        QCOMPARE(f.value(u"taken_after"_s), u"Any date"_s);
        QCOMPARE(f.value(u"media"_s), u"Photos"_s);
        QCOMPARE(f.value(u"music_players"_s), u"13 names"_s);
        QCOMPARE(f.value(u"ignored_inhibitors"_s), u"1 names"_s);
        const QVariantMap interval = f.at(u"interval"_s);
        QCOMPARE(interval.value(u"label"_s).toString(), u"Each picture for"_s);
        QCOMPARE(interval.value(u"kind"_s).toString(), u"stepper"_s);
        QCOMPARE(
            interval.value(u"hint"_s).toString(), u"How long one picture stays before the next"_s);
        QVERIFY(interval.value(u"enabled"_s).toBool());
        QCOMPARE(f.at(u"albums"_s).value(u"kind"_s).toString(), u"picker"_s);
        QCOMPARE(f.at(u"immich_key"_s).value(u"kind"_s).toString(), u"secret"_s);
        // The preview, the window's motion and margin follow the settings.
        const QVariantMap preview = f.model.preview();
        QCOMPARE(preview.value(u"clock"_s).toBool(), true);
        QCOMPARE(preview.value(u"date"_s).toBool(), true);
        QCOMPARE(preview.value(u"music"_s).toBool(), true);
        QCOMPARE(preview.value(u"style"_s).toString(), u"Aerial, text moves"_s);
        // The first place of the clock block is the bottom right, the credits above it.
        QCOMPARE(preview.value(u"clockX"_s).toDouble(), 1.0);
        QCOMPARE(preview.value(u"clockY"_s).toDouble(), 1.0);
        QCOMPARE(preview.value(u"creditsX"_s).toDouble(), 1.0);
        QCOMPARE(preview.value(u"creditsY"_s).toDouble(), 0.0);
        QVERIFY(preview.value(u"color"_s).value<QColor>().isValid());
        QVERIFY(preview.value(u"scrim"_s).value<QColor>().alphaF() > 0.35f);
        QCOMPARE(f.model.overscan(), 0.05);
        QCOMPARE(f.model.motionMs(), 150);
        QVERIFY(f.model.accent().isValid());
        // A change from elsewhere (configure over the bus) shows.
        QSignalSpy changed(&f.model, &SettingsController::rowsChanged);
        f.controller.execute(R"({"id":"c1","command":"configure","interval":90,
            "idle_timeout":5400,"albums":["a1","a2"],"cache_limit_mb":512,
            "paused_video_timeout":0,"taken_after":"2024-06-30","overscan":2,"motion":"reduced",
            "show_date":false,"style":"pan"})");
        QVERIFY(changed.size() >= 1);
        QCOMPARE(f.value(u"interval"_s), u"1 min 30 s"_s);
        QCOMPARE(f.value(u"idle_timeout"_s), u"1 h 30 min"_s);
        QCOMPARE(f.value(u"albums"_s), u"2 chosen"_s);
        QCOMPARE(f.value(u"cache_limit_mb"_s), u"512 MB"_s);
        QCOMPARE(f.value(u"paused_video_timeout"_s), u"Not at all"_s);
        QCOMPARE(f.value(u"taken_after"_s), u"2024-06-30"_s);
        QCOMPARE(f.model.overscan(), 0.02);
        QCOMPARE(f.model.motionMs(), 0);
        QCOMPARE(f.model.preview().value(u"date"_s).toBool(), false);
        QCOMPARE(f.model.preview().value(u"style"_s).toString(), u"Pan, text moves"_s);
    }

    void previewOnlyForTheVisualSections()
    {
        Fixture f;
        QVERIFY(!f.model.previewShown());
        f.press(Qt::Key_Down);
        QVERIFY(f.model.previewShown()); // Pictures, on the sections
        f.at(u"show_clock"_s);
        QVERIFY(f.model.previewShown());
        f.at(u"motion"_s);
        f.press(Qt::Key_Return);
        QVERIFY(!f.model.previewShown()); // not over the list of values
        f.press(Qt::Key_Escape);
        QVERIFY(f.model.previewShown());
        f.at(u"immich_server"_s);
        QVERIFY(!f.model.previewShown());
        f.at(u"music_players"_s);
        f.press(Qt::Key_Return);
        QVERIFY(!f.model.previewShown());
    }

    void burnInRowsAndTheirPreview()
    {
        Fixture f;
        QCOMPARE(f.value(u"burn_in_protection"_s), u"Standard"_s);
        QCOMPARE(f.value(u"clock_position"_s), u"Moving"_s);
        QCOMPARE(f.value(u"text_color"_s), u"Shifting"_s);
        QCOMPARE(f.value(u"relocate_minutes"_s), u"5 min"_s);
        // The level sets the rows below it.
        f.at(u"burn_in_protection"_s);
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().burnInProtection(), u"strong"_s);
        QCOMPARE(f.value(u"text_color"_s), u"Dim"_s);
        QCOMPARE(f.value(u"relocate_minutes"_s), u"2 min"_s);
        f.at(u"relocate_minutes"_s);
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().relocateMinutes(), 3);
        f.press(Qt::Key_Return);
        QCOMPARE(f.labels().first(), u"Default: 5 min"_s);
        QCOMPARE(f.labels().last(), u"1 h"_s);
        f.press(Qt::Key_Back);

        // While shown, the preview steps through the moves: another place, another colour.
        QSignalSpy previewed(&f.model, &SettingsController::previewChanged);
        f.at(u"burn_in_protection"_s);
        f.press(Qt::Key_Left); // back to standard
        const QVariantMap first = f.model.preview();
        f.model.advancePreview();
        const QVariantMap second = f.model.preview();
        QVERIFY(first.value(u"clockX"_s) != second.value(u"clockX"_s)
            || first.value(u"clockY"_s) != second.value(u"clockY"_s));
        QVERIFY(first.value(u"color"_s) != second.value(u"color"_s));
        QVERIFY(previewed.size() >= 2);
        // Strong hides nothing in the preview but dims it; a fixed place stays.
        f.at(u"clock_position"_s);
        f.press(Qt::Key_Return);
        f.choose(u"Top left"_s);
        QCOMPARE(f.controller.settings().clockPosition(), u"top_left"_s);
        f.model.advancePreview();
        QCOMPARE(f.model.preview().value(u"clockX"_s).toDouble(), 0.0);
        QCOMPARE(f.model.preview().value(u"clockY"_s).toDouble(), 0.0);
        QCOMPARE(f.model.preview().value(u"style"_s).toString(), u"Aerial"_s);
        // Hidden, it does not step.
        f.at(u"cache_limit_mb"_s);
        previewed.clear();
        f.model.advancePreview();
        QCOMPARE(previewed.size(), 0);
        // Its timer steps it every 3 s.
        f.at(u"show_clock"_s);
        QVERIFY(previewed.wait(4000));
    }

    // The picture quality row: its values, and a hint that counts the kept pictures it leaves.
    void pictureQualityRow()
    {
        Fixture f;
        const QVariantMap row = f.at(u"min_resolution"_s);
        QCOMPARE(row.value(u"label"_s).toString(), u"Picture quality"_s);
        QCOMPARE(row.value(u"kind"_s).toString(), u"choice"_s);
        QCOMPARE(row.value(u"value"_s).toString(), u"Any"_s);
        const QString general
            = u"Leaves out pictures smaller than this, which look soft on a large screen"_s;
        QCOMPARE(row.value(u"hint"_s).toString(), general);
        f.press(Qt::Key_Return);
        QCOMPARE(f.labels(),
            (QStringList { u"Default: Any"_s, u"Any"_s, u"HD or better"_s, u"4K or better"_s,
                u"At least this screen"_s }));
        f.choose(u"4K or better"_s);
        QCOMPARE(f.controller.settings().minResolution(), u"4k"_s);
        QCOMPARE(f.value(u"min_resolution"_s), u"4K or better"_s);
        // Nothing kept yet: what it does.
        const auto hint = [&f] { return f.at(u"min_resolution"_s).value(u"hint"_s).toString(); };
        QCOMPARE(hint(), general);

        QSignalSpy rows(&f.model, &SettingsController::rowsChanged);
        f.controller.setPictureCounts({ 10, 7, 2, 1, false });
        QVERIFY(!rows.isEmpty());
        QCOMPARE(hint(), u"7 of 10 kept pictures are 4K or better"_s);
        // The same counts again change nothing.
        rows.clear();
        f.controller.setPictureCounts({ 10, 7, 2, 1, false });
        QCOMPARE(rows.size(), 0);
        f.controller.setPictureCounts({ 10, 2, 8, 0, true });
        QCOMPARE(hint(), u"Only 2 kept pictures are 4K or better yet; showing all"_s);
        f.controller.setPictureCounts({ 10, 1, 9, 0, true });
        QCOMPARE(hint(), u"Only 1 kept picture is 4K or better yet; showing all"_s);
        f.controller.setPictureCounts({ 10, 0, 9, 1, true });
        QCOMPARE(hint(), u"No kept pictures are 4K or better yet; showing all"_s);
        f.press(Qt::Key_Left);
        QCOMPARE(f.controller.settings().minResolution(), u"hd"_s);
        QCOMPARE(hint(), u"No kept pictures are HD or better yet; showing all"_s);

        // At least this screen: the screen's size, until pictures are counted.
        f.press(Qt::Key_Right);
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().minResolution(), u"screen"_s);
        QCOMPARE(hint(), u"No kept pictures are as large as this screen yet; showing all"_s);
        f.controller.setPictureCounts({ 4, 4, 0, 0, false });
        QCOMPARE(hint(), u"4 of 4 kept pictures are as large as this screen"_s);
        f.controller.setPictureCounts({ });
        QCOMPARE(hint(), general); // the screen's size is not known
        f.screen = QSize(3840, 2160);
        QCOMPARE(hint(),
            u"Only pictures that fill this screen's 3840 x 2160 pixels without enlarging"_s);
        // Any leaves nothing out.
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().minResolution(), u"any"_s);
        f.controller.setPictureCounts({ 10, 10, 0, 0, false });
        QCOMPARE(hint(), general);
    }

    // The shape row: its values, and a hint that says what a panorama is on this screen and
    // counts the kept ones, together with the quality.
    void pictureShapeRow()
    {
        Fixture f;
        const QVariantMap row = f.at(u"picture_shape"_s);
        QCOMPARE(row.value(u"label"_s).toString(), u"Pictures to show"_s);
        QCOMPARE(row.value(u"value"_s).toString(), u"All"_s);
        const QString general
            = u"Panoramas only: the wide pictures that travel across the screen"_s;
        QCOMPARE(row.value(u"hint"_s).toString(), general);
        f.press(Qt::Key_Return);
        QCOMPARE(f.labels(), (QStringList { u"Default: All"_s, u"All"_s, u"Panoramas only"_s }));
        f.choose(u"Panoramas only"_s);
        QCOMPARE(f.controller.settings().pictureShape(), u"panorama"_s);
        const auto hint
            = [&f](const QString &key) { return f.at(key).value(u"hint"_s).toString(); };
        // Nothing kept: what a panorama is here; 1080p until the screen is known.
        QCOMPARE(hint(u"picture_shape"_s),
            u"Only pictures at least 2.96 times as wide as tall, which travel across this screen"_s);
        f.screen = QSize(1600, 1200);
        QCOMPARE(hint(u"picture_shape"_s),
            u"Only pictures at least 2.22 times as wide as tall, which travel across this screen"_s);
        // The quality row says what it does while its own setting is Any.
        QCOMPARE(hint(u"min_resolution"_s),
            u"Leaves out pictures smaller than this, which look soft on a large screen"_s);
        f.controller.setPictureCounts({ 20, 5, 0, 0, false, 15 });
        QCOMPARE(hint(u"picture_shape"_s), u"5 of 20 kept pictures are panoramas"_s);
        QCOMPARE(hint(u"min_resolution"_s),
            u"Leaves out pictures smaller than this, which look soft on a large screen"_s);
        // With a quality too, both rows count the same pictures.
        f.at(u"min_resolution"_s);
        f.press(Qt::Key_Right);
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().minResolution(), u"4k"_s);
        f.controller.setPictureCounts({ 20, 3, 2, 0, false, 15 });
        QCOMPARE(hint(u"picture_shape"_s), u"3 of 20 kept pictures are 4K or better panoramas"_s);
        QCOMPARE(hint(u"min_resolution"_s), u"3 of 20 kept pictures are 4K or better panoramas"_s);
        f.controller.setPictureCounts({ 20, 0, 5, 0, true, 15 });
        QCOMPARE(hint(u"picture_shape"_s),
            u"No kept pictures are 4K or better panoramas yet; showing all"_s);
        f.at(u"min_resolution"_s);
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().minResolution(), u"screen"_s);
        QCOMPARE(hint(u"min_resolution"_s),
            u"No kept pictures are panoramas as large as this screen yet; showing all"_s);
        // All pictures again: the quality row alone.
        f.at(u"picture_shape"_s);
        f.press(Qt::Key_Left);
        QCOMPARE(f.controller.settings().pictureShape(), u"any"_s);
        QCOMPARE(hint(u"picture_shape"_s), general);
        QCOMPARE(hint(u"min_resolution"_s),
            u"No kept pictures are as large as this screen yet; showing all"_s);
    }

    void statusCard()
    {
        FakeImmich server;
        Fixture f;
        QCOMPARE(keysOf(f.model.status(), "label"),
            (QStringList {
                u"Version"_s, u"Service"_s, u"Bridge"_s, u"Immich"_s, u"Pictures kept"_s }));
        QCOMPARE(f.status(0), u"1.0.0"_s);
        QCOMPARE(f.status(1), u"Running"_s);
        QCOMPARE(f.status(2), u"Not running"_s);
        QCOMPARE(f.status(3), u"Not set up"_s);
        QCOMPARE(f.status(4), u"0 MB of 1 GB"_s);
        f.model.setBridgePresent(true);
        QCOMPARE(f.status(2), u"Running"_s);
        f.bytes = qint64(300) << 20;
        QCOMPARE(f.status(4), u"300 MB of 1 GB"_s);
        QSignalSpy changed(&f.model, &SettingsController::statusChanged);
        f.controller.execute(R"({"id":"s1","command":"start"})");
        QVERIFY(!changed.isEmpty());
        QCOMPARE(f.status(1), u"Showing pictures"_s);
        f.setUp(server, server.key);
        QCOMPARE(f.status(3), u"Not connected yet"_s);
        f.at(u"test_connection"_s);
        f.press(Qt::Key_Return);
        f.settle();
        QCOMPARE(f.status(3), u"Connected"_s);
    }

    void leftAndRightChangeAtOnce()
    {
        Fixture f;
        f.at(u"enabled"_s);
        QVERIFY(f.press(Qt::Key_Left)); // a switch: Left is off
        QCOMPARE(f.model.message(), u"Saved"_s);
        QCOMPARE(f.value(u"enabled"_s), u"Off"_s);
        QVERIFY(!f.store.load({ u"all"_s }).enabled());
        f.press(Qt::Key_Left); // already off
        QCOMPARE(f.value(u"enabled"_s), u"Off"_s);
        f.press(Qt::Key_Return); // OK switches it
        QCOMPARE(f.value(u"enabled"_s), u"On"_s);
        f.press(Qt::Key_Right); // already on
        QCOMPARE(f.value(u"enabled"_s), u"On"_s);
        f.at(u"interval"_s);
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().interval(), 60);
        f.press(Qt::Key_Left);
        f.press(Qt::Key_Left);
        QCOMPARE(f.controller.settings().interval(), 30);
        // Between two steps: the next one up or down.
        f.controller.execute(R"({"id":"c2","command":"configure","interval":50})");
        f.press(Qt::Key_Left);
        QCOMPARE(f.controller.settings().interval(), 45);
        f.controller.execute(R"({"id":"c2b","command":"configure","interval":50})");
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().interval(), 60);
        // Held down, numbers speed up: one step for four repeats, then two.
        f.controller.execute(R"({"id":"c2c","command":"configure","interval":5})");
        f.press(Qt::Key_Right);
        for (int i = 0; i < 4; ++i)
            f.press(Qt::Key_Right, true);
        QCOMPARE(f.controller.settings().interval(), 45);
        f.press(Qt::Key_Right, true);
        QCOMPARE(f.controller.settings().interval(), 90);
        f.press(Qt::Key_Left); // released: one again
        QCOMPARE(f.controller.settings().interval(), 60);
        // At the ends nothing moves.
        f.controller.execute(R"({"id":"c3","command":"configure","interval":3600})");
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().interval(), 3600);
        f.controller.execute(R"({"id":"c4","command":"configure","interval":5})");
        f.press(Qt::Key_Left);
        QCOMPARE(f.controller.settings().interval(), 5);
        f.at(u"cache_limit_mb"_s);
        f.press(Qt::Key_Right);
        QCOMPARE(f.value(u"cache_limit_mb"_s), u"2 GB"_s);
        f.at(u"idle_timeout"_s);
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().idleTimeout(), 600);
        f.at(u"paused_video_timeout"_s);
        f.press(Qt::Key_Left);
        QCOMPARE(f.controller.settings().pausedVideoTimeout(), 120);
        f.at(u"overscan"_s);
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().overscan(), 6);
        // Choices wrap around.
        f.at(u"style"_s);
        f.press(Qt::Key_Left);
        QCOMPARE(f.controller.settings().style(), u"panorama"_s);
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().style(), u"kenburns"_s);
        f.at(u"collection"_s);
        f.press(Qt::Key_Right);
        QVERIFY(f.controller.settings().collection() != u"all"_s);
        f.at(u"media"_s);
        f.press(Qt::Key_Right);
        QCOMPARE(f.value(u"media"_s), u"Videos"_s);
        // A key otherwise only the settings file sets, applied and saved at once.
        f.at(u"idle_source"_s);
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().idleSource(), u"input_only"_s);
        QCOMPARE(f.store.load({ u"all"_s }).idleSource(), u"input_only"_s);
        // Immich cannot be chosen before it is set up.
        f.at(u"source"_s);
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().source(), u"scenic"_s);
        QCOMPARE(f.model.message(), u"Enter the Immich server and key first"_s);
        // Right on a row without a value does nothing; Left goes back to the sections.
        f.at(u"albums"_s);
        QVERIFY(!f.press(Qt::Key_Right));
        QCOMPARE(f.model.page(), u"rows"_s);
        QVERIFY(f.press(Qt::Key_Left));
        QCOMPARE(f.model.page(), u"sections"_s);
        // Up and Down stop at the ends of the rows.
        f.at(u"preview"_s);
        f.press(Qt::Key_Up);
        QCOMPARE(f.model.row(), 0);
        f.at(u"paused_video_timeout"_s);
        f.press(Qt::Key_Down);
        QCOMPARE(f.model.row(), 4);
    }

    void choicePagesStartWithTheDefault()
    {
        Fixture f;
        f.at(u"style"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"choices"_s);
        QCOMPARE(f.model.pageTitle(), u"Motion style"_s);
        QCOMPARE(f.model.pageHint(), u"How each picture moves while it shows"_s);
        QCOMPARE(f.labels(),
            (QStringList { u"Default: Aerial"_s, u"Aerial"_s, u"Pan"_s, u"Cross-fade"_s, u"Still"_s,
                u"Pan panoramas only"_s }));
        QCOMPARE(f.model.item(), 1); // the cursor starts on the value in use
        QVERIFY(f.model.items().at(1).toMap().value(u"selected"_s).toBool());
        f.press(Qt::Key_Up);
        f.press(Qt::Key_Up);
        QCOMPARE(f.model.item(), 0);
        f.choose(u"Pan"_s);
        QCOMPARE(f.model.page(), u"rows"_s);
        QCOMPARE(f.model.row(), 6); // back on the row
        QCOMPARE(f.controller.settings().style(), u"pan"_s);
        QCOMPARE(f.model.message(), u"Saved"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.item(), 2);
        f.choose(u"Default: Aerial"_s);
        QCOMPARE(f.controller.settings().style(), u"kenburns"_s);
        // Numbers list their steps.
        f.at(u"overscan"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.labels().size(), 12);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Down);
        QCOMPARE(f.model.item(), 11); // Down at the end stays
        f.choose(u"0 %"_s);
        QCOMPARE(f.controller.settings().overscan(), 0);
        f.at(u"collection"_s);
        f.press(Qt::Key_Return);
        f.choose(u"Forests"_s);
        QCOMPARE(f.value(u"collection"_s), u"Forests"_s);
        // Back leaves without a change.
        f.at(u"interval"_s);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model.page(), u"rows"_s);
        QCOMPARE(f.controller.settings().interval(), 45);
        // A date: the default, or a date of one's own.
        f.at(u"taken_after"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.labels(), (QStringList { u"Default: Any date"_s, u"Enter a date…"_s }));
        QCOMPARE(f.model.item(), 0);
    }

    void datesAreTypedAndValidated()
    {
        Fixture f;
        f.at(u"taken_after"_s);
        f.press(Qt::Key_Return);
        f.choose(u"Enter a date…"_s);
        QCOMPARE(f.model.page(), u"entry"_s);
        QCOMPARE(f.model.pageTitle(), u"Taken after"_s);
        QCOMPARE(f.model.pageHint(), u"Only photos taken on or after this date"_s);
        QCOMPARE(f.model.editText(), QString());
        QCOMPARE(f.model.editPlaceholder(), u"2024-06-30, or empty for any date"_s);
        QVERIFY(f.model.editHints() & Qt::ImhPreferNumbers);
        QVERIFY(!f.model.editSecret());
        // The text field has the other keys.
        QVERIFY(!f.press(Qt::Key_Left));
        // The validation of `configure` refuses it, says why, and the entry stays open.
        QVERIFY(!f.model.submitText(u"2024-02-30"_s));
        QCOMPARE(f.model.message(), u"taken_after must be a date such as 2024-06-30, or null"_s);
        QCOMPARE(f.model.page(), u"entry"_s);
        // Back returns to the choices, on the item that opened the entry.
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model.page(), u"choices"_s);
        QCOMPARE(f.model.item(), 1);
        QCOMPARE(f.model.message(), QString());
        f.press(Qt::Key_Return);
        QVERIFY(f.model.submitText(u" 2024-06-01 "_s));
        QCOMPARE(f.controller.settings().takenAfter(), u"2024-06-01"_s);
        QCOMPARE(f.model.page(), u"rows"_s);
        QCOMPARE(f.model.message(), u"Saved"_s);
        // Later than "taken before" is refused as a whole.
        f.at(u"taken_before"_s);
        f.press(Qt::Key_Return);
        f.choose(u"Enter a date…"_s);
        QVERIFY(!f.model.submitText(u"2024-01-01"_s));
        QCOMPARE(f.model.message(), u"taken_after is later than taken_before"_s);
        QVERIFY(f.model.submitText(u"2024-12-31"_s));
        // The entry starts from the date set; empty is any date.
        f.at(u"taken_after"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.item(), 1);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.editText(), u"2024-06-01"_s);
        QVERIFY(f.model.submitText(QString()));
        QVERIFY(f.controller.settings().takenAfter().isEmpty());
        f.at(u"taken_before"_s);
        f.press(Qt::Key_Return);
        f.choose(u"Default: Any date"_s);
        QVERIFY(f.controller.settings().takenBefore().isEmpty());
        // Nothing open: nothing to submit, and no text.
        QVERIFY(!f.model.submitText(u"x"_s));
        QCOMPARE(f.model.editText(), QString());
    }

    void listsAddRemoveAndReset()
    {
        Fixture f;
        f.at(u"music_players"_s);
        QCOMPARE(f.model.hint(), u"OK: open the list   Left or Back: sections"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"list"_s);
        QCOMPARE(f.model.item(), 1); // on "Add…"
        QCOMPARE(f.model.pageTitle(), u"Music players"_s);
        QVERIFY(f.model.pageHint().endsWith(u" (13 of 32)"_s));
        QStringList labels = f.labels();
        QCOMPARE(labels.size(), 16);
        QVERIFY(labels.first().startsWith(u"Default: sendspin, spotify, mpd"_s));
        QCOMPARE(labels.at(1), u"Add…"_s);
        QCOMPARE(labels.at(2), u"sendspin"_s);
        QCOMPARE(labels.last(), u"Remove all"_s);
        QVERIFY(f.model.items().last().toMap().value(u"destructive"_s).toBool());
        QCOMPARE(f.model.hint(), u"Up/Down: move   OK: add   Back: done"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"entry"_s);
        QCOMPARE(f.model.pageTitle(), u"Add to music players"_s);
        QCOMPARE(f.model.editText(), QString());
        QCOMPARE(f.model.editPlaceholder(), u"spotify"_s);
        QVERIFY(f.model.editHints() & Qt::ImhPreferLowercase);
        QVERIFY(!f.model.submitText(u"not/valid"_s));
        QCOMPARE(f.model.message(), u"music_players has an item that is not valid"_s);
        QVERIFY(!f.model.submitText(u"spotify"_s));
        QCOMPARE(f.model.message(), u"music_players names an item twice"_s);
        QVERIFY(f.model.submitText(u" kodi "_s));
        QCOMPARE(f.model.page(), u"list"_s);
        QCOMPARE(f.model.message(), u"Added kodi"_s);
        QCOMPARE(f.model.item(), 15); // on the new entry
        QCOMPARE(f.labels().at(15), u"kodi"_s);
        QCOMPARE(f.controller.settings().musicPlayers().size(), 14);
        // OK on an entry asks before removing it; Cancel is focused.
        QCOMPARE(f.model.hint(), u"Up/Down: move   OK: remove   Back: done"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"confirm"_s);
        QCOMPARE(f.model.pageTitle(), u"Remove kodi?"_s);
        QCOMPARE(f.labels(), (QStringList { u"Cancel"_s, u"Remove"_s }));
        QCOMPARE(f.model.item(), 0);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"list"_s);
        QCOMPARE(f.model.item(), 14); // the entry before it
        QCOMPARE(f.controller.settings().musicPlayers().size(), 13);
        // Remove all, after Back from its question.
        f.press(Qt::Key_Down);
        QCOMPARE(f.model.item(), 15);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.pageTitle(), u"Remove all music players?"_s);
        f.press(Qt::Key_Back);
        QCOMPARE(f.model.page(), u"list"_s);
        QCOMPARE(f.model.item(), 15);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Right);
        f.press(Qt::Key_Return);
        QVERIFY(f.controller.settings().musicPlayers().isEmpty());
        QCOMPARE(f.labels().size(), 2); // the default and "Add…"
        QCOMPARE(f.labels().at(1), u"Add…"_s);
        QCOMPARE(f.model.item(), 1);
        // The default back.
        f.press(Qt::Key_Up);
        QCOMPARE(f.model.hint(), u"Up/Down: move   OK: back to the default   Back: done"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.controller.settings().musicPlayers().size(), 13);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model.page(), u"rows"_s);
        QCOMPARE(f.value(u"music_players"_s), u"13 names"_s);
        // Back from the entry of a list goes to "Add…".
        f.at(u"ignored_inhibitors"_s);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.editPlaceholder(), u"org.kde.plasmashell"_s);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model.page(), u"list"_s);
        QCOMPARE(f.model.item(), 1);
        // The bus still cannot set what only the television sets.
        const QJsonObject reply = QJsonDocument::fromJson(
            f.controller.execute(R"({"id":"r1","command":"configure","music_players":["x"]})"))
                                      .object();
        QVERIFY(!reply.value(u"ok"_s).toBool());
    }

    void unsavedChangeSaysSo()
    {
        QTemporaryDir temp;
        QFile blocker(temp.filePath(u"file"_s));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        Fixture f(temp.filePath(u"file/config"_s));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"cannot create"_s));
        f.at(u"enabled"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.message(), u"The settings could not be saved"_s);
        QCOMPARE(f.value(u"enabled"_s), u"On"_s);
        f.at(u"immich_server"_s);
        f.press(Qt::Key_Return);
        QVERIFY(!f.model.submitText(u"https://immich.example"_s));
        QCOMPARE(f.model.message(), u"The Immich settings could not be saved"_s);
        QCOMPARE(f.model.page(), u"entry"_s);
        // A confirmed reset that cannot be saved says so.
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"cannot create"_s));
        f.at(u"reset_all"_s);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.message(), u"The settings could not be saved"_s);
    }

    void serverAddressIsTypedAndChecked()
    {
        Fixture f;
        f.at(u"immich_server"_s);
        QCOMPARE(f.model.hint(), u"OK: type it   Left or Back: sections"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"entry"_s);
        QCOMPARE(f.model.pageTitle(), u"Immich server"_s);
        QCOMPARE(f.model.editText(), QString());
        QCOMPARE(f.model.editPlaceholder(), u"https://photos.example.org"_s);
        QVERIFY(f.model.editHints() & Qt::ImhUrlCharactersOnly);
        QVERIFY(!f.model.submitText(u"ftp://immich.example"_s));
        QVERIFY(f.model.message().contains(u"http://"_s));
        QCOMPARE(f.model.page(), u"entry"_s);
        QVERIFY(f.model.submitText(u" https://immich.example:2283/api/ "_s));
        QCOMPARE(f.model.page(), u"rows"_s);
        QCOMPARE(f.model.message(), u"Saved"_s);
        QCOMPARE(f.value(u"immich_server"_s), u"https://immich.example:2283"_s);
        QCOMPARE(f.store.loadSecrets().immichUrl, u"https://immich.example:2283"_s);
        QCOMPARE(f.applied.size(), 1);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.editText(), u"https://immich.example:2283"_s);
        // Back leaves the entry unchanged, on the row.
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model.page(), u"rows"_s);
        QCOMPARE(f.model.row(), 0);
        QCOMPARE(f.applied.size(), 1);
        // An empty address forgets the server.
        f.press(Qt::Key_Return);
        QVERIFY(f.model.submitText(QString()));
        QCOMPARE(f.value(u"immich_server"_s), u"Not set"_s);
    }

    void keyIsWriteOnly()
    {
        const QString key = u"secret-key-123"_s;
        Fixture f;
        f.at(u"immich_key"_s);
        f.press(Qt::Key_Return);
        QVERIFY(f.model.editSecret());
        QCOMPARE(f.model.editPlaceholder(), u"API key"_s);
        QVERIFY(f.model.editHints() & Qt::ImhSensitiveData);
        QVERIFY(f.model.editHints() & Qt::ImhHiddenText);
        QVERIFY(!f.model.submitText(u"two words"_s));
        QVERIFY(!f.model.submitText(QString(513, u'k')));
        QCOMPARE(f.model.message(), u"That is not an API key"_s);
        QVERIFY(f.model.submitText(key));
        QCOMPARE(f.store.loadSecrets().immichApiKey, key);
        QVERIFY(!f.model.editSecret());
        f.press(Qt::Key_Return);
        // Typed into the open entry again (not saved): still nothing the view can read holds it.
        f.model.edited(key);
        QVERIFY(!f.model.entryButtons().contains(u"Clear"_s));
        // Nothing the view can read holds it: no property, no row, not the entry's text.
        QCOMPARE(f.model.editText(), QString());
        const QMetaObject *meta = f.model.metaObject();
        for (int i = 0; i < meta->propertyCount(); ++i) {
            const QByteArray text
                = QJsonDocument::fromVariant(meta->property(i).read(&f.model)).toJson()
                + meta->property(i).read(&f.model).toString().toUtf8();
            QVERIFY2(!text.contains(key.toUtf8()), meta->property(i).name());
        }
        for (int i = meta->methodOffset(); i < meta->methodCount(); ++i) {
            if (meta->method(i).methodType() == QMetaMethod::Signal)
                QVERIFY(meta->method(i).parameterCount() == 0);
        }
        QVERIFY(!QJsonDocument(f.controller.getState()).toJson().contains(key.toUtf8()));
        QCOMPARE(f.value(u"immich_key"_s), u"Saved"_s);
        // An empty key forgets it.
        f.press(Qt::Key_Return);
        QVERIFY(f.model.submitText(QString()));
        QCOMPARE(f.value(u"immich_key"_s), u"Not set"_s);
    }

    // The text entry's state machine: the field has the focus first, without the on-screen
    // keyboard; OK toggles it while the text is unchanged and saves once it has changed; Down goes
    // to Save, Clear (where empty means something) and Cancel; Back closes the keyboard first,
    // then leaves.
    void textEntryFieldKeyboardAndButtons()
    {
        Fixture f;
        QSignalSpy reset(&f.model, &SettingsController::fieldReset);
        QSignalSpy keyboard(&f.model, &SettingsController::keyboardChanged);
        f.at(u"immich_server"_s);
        // Text from before the entry opened is not kept.
        f.model.edited(u"stale"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"entry"_s);
        QVERIFY(reset.size() > 0);
        QCOMPARE(f.model.entryButtons(), (QStringList { u"Save"_s, u"Clear"_s, u"Cancel"_s }));
        QCOMPARE(f.model.entryButton(), -1);
        QVERIFY(!f.model.keyboardShown());
        QCOMPARE(f.model.hint(),
            u"Type on a keyboard   OK: on-screen keyboard   Down: Save   Back: cancel"_s);
        // Typing, the caret and Backspace are the field's; Up stays in it.
        QVERIFY(!f.press(Qt::Key_A));
        QVERIFY(!f.press(Qt::Key_Left));
        QVERIFY(!f.press(Qt::Key_Right));
        QVERIFY(!f.press(Qt::Key_Backspace));
        QVERIFY(f.press(Qt::Key_Up));
        QCOMPARE(f.model.page(), u"entry"_s);

        // OK (Return or Select) on the unchanged field opens and closes the keyboard.
        f.model.setKeyboardRect(kKeyboard);
        QCOMPARE(f.model.keyboardRect(), QRectF());
        keyboard.clear();
        QVERIFY(f.press(Qt::Key_Return));
        QVERIFY(f.model.keyboardShown());
        QVERIFY(keyboard.size() > 0);
        QCOMPARE(f.model.keyboardRect(), kKeyboard);
        QCOMPARE(f.model.hint(), u"Type on the on-screen keyboard   Back: hide the keyboard"_s);
        f.press(Qt::Key_Return);
        QVERIFY(!f.model.keyboardShown());
        QCOMPARE(f.model.keyboardRect(), QRectF());
        f.press(Qt::Key_Select);
        QVERIFY(f.model.keyboardShown());
        f.press(Qt::Key_Select);
        QVERIFY(!f.model.keyboardShown());
        // Back closes the keyboard and stays.
        f.press(Qt::Key_Enter);
        f.press(Qt::Key_Back);
        QVERIFY(!f.model.keyboardShown());
        QCOMPARE(f.model.page(), u"entry"_s);
        // The keyboard closed by its own key (the input method says it is hidden).
        QInputMethod *inputMethod = QGuiApplication::inputMethod();
        f.press(Qt::Key_Select);
        Q_EMIT inputMethod->visibleChanged();
        QVERIFY(!f.model.keyboardShown());
        keyboard.clear();
        Q_EMIT inputMethod->visibleChanged();
        QCOMPARE(keyboard.size(), 0);
        // The rectangle comes from the input method (none offscreen).
        Q_EMIT inputMethod->keyboardRectangleChanged();
        f.press(Qt::Key_Select);
        QCOMPARE(f.model.keyboardRect(), inputMethod->keyboardRectangle());
        f.press(Qt::Key_Select);

        // A changed text: OK saves (a refusal keeps the page and the text), Select still toggles.
        f.model.edited(u"ftp://immich.example"_s);
        QCOMPARE(f.model.hint(), u"Type on a keyboard   OK: save   Down: Save   Back: cancel"_s);
        f.press(Qt::Key_Select);
        QCOMPARE(f.model.hint(),
            u"Type on the on-screen keyboard   Enter: save   Back: hide the keyboard"_s);
        f.press(Qt::Key_Return);
        QVERIFY(f.model.message().contains(u"http://"_s));
        QCOMPARE(f.model.page(), u"entry"_s);
        QVERIFY(f.model.keyboardShown());
        // Refused and unchanged since: OK closes the keyboard again.
        f.press(Qt::Key_Return);
        QVERIFY(!f.model.keyboardShown());
        QVERIFY(f.applied.isEmpty());

        // Down (or Tab) goes to the buttons and closes the keyboard; Left/Right move, Up and
        // Backtab return.
        f.press(Qt::Key_Select);
        f.press(Qt::Key_Down);
        QCOMPARE(f.model.entryButton(), 0);
        QVERIFY(!f.model.keyboardShown());
        QCOMPARE(
            f.model.hint(), u"Left/Right: choose   OK: save   Up: text field   Back: cancel"_s);
        QVERIFY(f.press(Qt::Key_Down));
        QVERIFY(!f.press(Qt::Key_A));
        f.press(Qt::Key_Right);
        QCOMPARE(f.model.entryButton(), 1);
        QVERIFY(f.model.hint().contains(u"OK: clear"_s));
        f.press(Qt::Key_Tab);
        f.press(Qt::Key_Right);
        QCOMPARE(f.model.entryButton(), 2);
        f.press(Qt::Key_Left);
        f.press(Qt::Key_Left);
        f.press(Qt::Key_Left);
        QCOMPARE(f.model.entryButton(), 0);
        f.press(Qt::Key_Backtab);
        QCOMPARE(f.model.entryButton(), -1);
        f.press(Qt::Key_Tab);
        QCOMPARE(f.model.entryButton(), 0);
        f.press(Qt::Key_Up);
        QCOMPARE(f.model.entryButton(), -1);
        // Save refuses the same text again, and keeps the focus on Save.
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"entry"_s);
        QCOMPARE(f.model.entryButton(), 0);
        QVERIFY(!f.model.message().isEmpty());
        // Cancel, and Back on a button, leave without saving.
        f.press(Qt::Key_Right);
        f.press(Qt::Key_Right);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"rows"_s);
        f.press(Qt::Key_Return);
        f.model.edited(u"https://no.example"_s);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model.page(), u"rows"_s);
        // Escape on the field (keyboard closed) leaves too.
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model.page(), u"rows"_s);
        QVERIFY(f.applied.isEmpty());
        // Save on the button saves; the on-screen keyboard goes with the page.
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Return);
        QVERIFY(f.model.keyboardShown());
        f.model.edited(u"https://immich.example"_s);
        f.press(Qt::Key_Down);
        QVERIFY(!f.model.keyboardShown());
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"rows"_s);
        QCOMPARE(f.store.loadSecrets().immichUrl, u"https://immich.example"_s);
        // The entry starts from the address; Clear empties the field (and saves nothing), the
        // field has the focus again, unchanged; Save then forgets the server.
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.editText(), u"https://immich.example"_s);
        reset.clear();
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Right);
        f.press(Qt::Key_Return);
        QCOMPARE(reset.size(), 1);
        QCOMPARE(f.model.editText(), QString());
        QCOMPARE(f.model.entryButton(), -1);
        QCOMPARE(f.model.page(), u"entry"_s);
        QCOMPARE(f.store.loadSecrets().immichUrl, u"https://immich.example"_s);
        QCOMPARE(f.model.hint(),
            u"Type on a keyboard   OK: on-screen keyboard   Down: Save   Back: cancel"_s);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.value(u"immich_server"_s), u"Not set"_s);
        // A date has Clear too (empty is any date); a list entry has not.
        f.at(u"taken_after"_s);
        f.press(Qt::Key_Return);
        f.choose(u"Enter a date…"_s);
        QCOMPARE(f.model.entryButtons().size(), 3);
        f.model.edited(u"2024-06-01"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.controller.settings().takenAfter(), u"2024-06-01"_s);
        f.at(u"music_players"_s);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.entryButtons(), (QStringList { u"Save"_s, u"Cancel"_s }));
        // Back from a list entry returns to "Add…".
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Right);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"list"_s);
        QCOMPARE(f.model.item(), 1);
    }

    void testConnectionReportsEachError_data()
    {
        QTest::addColumn<QString>("problem");
        QTest::addColumn<QString>("expected");
        QTest::newRow("ok") << QString() << u"Connected: 2 albums, 1 people"_s;
        QTest::newRow("not configured") << u"none"_s << u"Enter the server and the key first"_s;
        QTest::newRow("unreachable") << u"down"_s << u"The server cannot be reached"_s;
        QTest::newRow("wrong key") << u"key"_s << u"The server refused the key"_s;
        QTest::newRow("asset.read")
            << u"asset.read"_s << u"The key lacks the permission asset.read"_s;
        QTest::newRow("album.read")
            << u"album.read"_s << u"The key lacks the permission album.read"_s;
        QTest::newRow("person.read")
            << u"person.read"_s << u"The key lacks the permission person.read"_s;
        QTest::newRow("odd answer") << u"odd"_s << u"The server gave an unexpected answer"_s;
    }

    void testConnectionReportsEachError()
    {
        QFETCH(QString, problem);
        QFETCH(QString, expected);
        FakeImmich server;
        server.albums = { { FakeImmich::uuid(0x201), u"Holiday"_s },
            { FakeImmich::uuid(0x202), u"Garden"_s } };
        server.people = { { FakeImmich::uuid(0x101), u"Ann"_s } };
        Fixture f;
        if (problem != u"none"_s)
            f.setUp(server, problem == u"key"_s ? u"wrong"_s : server.key);
        if (problem == u"down"_s)
            server.serverDown = true;
        if (problem.contains(u'.'))
            server.permissions.remove(problem);
        fake::FakeHttp odd;
        if (problem == u"odd"_s) {
            odd.route(u"/api/server/version"_s, { 200, R"({"major":3,"minor":4,"patch":2})" });
            odd.route(u"/api/search/random"_s, { 200, "[]" });
            odd.route(u"/api/albums"_s, { 200, "{}" });
            f.immich.setServer(QUrl(odd.origin()), u"k"_s);
        }
        f.at(u"test_connection"_s);
        QCOMPARE(f.model.hint(), u"OK: do it   Left or Back: sections"_s);
        f.press(Qt::Key_Return);
        f.settle();
        QCOMPARE(f.model.message(), expected);
    }

    void pickersLoadNamesAndStoreIds()
    {
        FakeImmich server;
        server.albums = { { FakeImmich::uuid(0x201), u"Holiday"_s },
            { FakeImmich::uuid(0x202), u"Garden"_s } };
        server.people
            = { { FakeImmich::uuid(0x101), u"Ann"_s }, { FakeImmich::uuid(0x102), u"Ben"_s } };
        server.tags = { { FakeImmich::uuid(0x301), u"Places/Alps"_s } };
        Fixture f;
        // Not set up: no picker.
        f.at(u"albums"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"rows"_s);
        QCOMPARE(f.model.message(), u"Enter the server and the key first"_s);
        f.setUp(server, server.key);
        // An album the server no longer lists stays chosen.
        const QString gone = FakeImmich::uuid(0x2ff);
        f.controller.execute(
            (u"{\"id\":\"c5\",\"command\":\"configure\",\"albums\":[\""_s + gone + u"\"]}"_s)
                .toUtf8());
        f.at(u"albums"_s);
        QCOMPARE(f.model.hint(),
            u"OK: choose from the server   Left or Back: sections   Default: All"_s);
        f.press(Qt::Key_Return);
        QVERIFY(f.model.busy());
        QCOMPARE(f.model.message(), u"Asking the server…"_s);
        f.settle();
        QCOMPARE(f.model.page(), u"picker"_s);
        QCOMPARE(f.model.item(), 1);
        QCOMPARE(f.model.pageTitle(), u"Albums"_s);
        QCOMPARE(f.labels(), (QStringList { u"Default: All"_s, u"Holiday"_s, u"Garden"_s }));
        QVERIFY(!f.model.items().at(1).toMap().value(u"selected"_s).toBool());
        QCOMPARE(f.model.hint(), u"Up/Down: move   OK: mark or unmark   Back: save"_s);
        f.choose(u"Garden"_s);
        QVERIFY(f.model.items().at(2).toMap().value(u"selected"_s).toBool());
        f.press(Qt::Key_Back); // saves
        QCOMPARE(f.model.page(), u"rows"_s);
        QCOMPARE(f.controller.settings().albums(), (QStringList { FakeImmich::uuid(0x202), gone }));
        QCOMPARE(f.value(u"albums"_s), u"2 chosen"_s);
        // The default clears the choice, the unlisted one too.
        f.press(Qt::Key_Return);
        f.settle();
        f.press(Qt::Key_Up);
        QCOMPARE(f.model.hint(), u"Up/Down: move   OK: back to the default   Back: done"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"rows"_s);
        QVERIFY(f.controller.settings().albums().isEmpty());

        f.at(u"people"_s);
        f.press(Qt::Key_Return);
        f.settle();
        QCOMPARE(f.model.page(), u"picker"_s);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Return); // and off again
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.controller.settings().people(), QStringList { FakeImmich::uuid(0x102) });

        f.at(u"tags"_s);
        f.press(Qt::Key_Return);
        f.settle();
        QCOMPARE(f.labels(), (QStringList { u"Default: Any"_s, u"Places/Alps"_s }));
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.controller.settings().tags(), QStringList { FakeImmich::uuid(0x301) });
        QCOMPARE(f.value(u"tags"_s), u"1 chosen"_s);

        // A server with nothing to choose: only the default.
        server.tags.clear();
        f.press(Qt::Key_Return);
        f.settle();
        QCOMPARE(f.labels(), QStringList { u"Default: Any"_s });
        QCOMPARE(f.model.item(), 0);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.controller.settings().tags(), QStringList { FakeImmich::uuid(0x301) });

        // Pickers the key may not read.
        server.permissions.remove(u"tag.read"_s);
        f.press(Qt::Key_Return);
        f.settle();
        QCOMPARE(f.model.page(), u"rows"_s);
        QCOMPARE(f.model.message(), u"The key lacks the permission tag.read"_s);
        server.permissions.remove(u"person.read"_s);
        f.at(u"people"_s);
        f.press(Qt::Key_Return);
        f.settle();
        QCOMPARE(f.model.message(), u"The key lacks the permission person.read"_s);
        server.permissions.remove(u"album.read"_s);
        f.at(u"albums"_s);
        f.press(Qt::Key_Return);
        f.settle();
        QCOMPARE(f.model.message(), u"The key lacks the permission album.read"_s);

        // Now Immich can be the source.
        f.at(u"source"_s);
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().source(), u"immich"_s);
        f.at(u"people_match"_s);
        f.press(Qt::Key_Right);
        QCOMPARE(f.value(u"people_match"_s), u"All of them"_s);
    }

    void pickerAnsweredLateDoesNotOpen()
    {
        FakeImmich server;
        server.albums = { { FakeImmich::uuid(0x201), u"Holiday"_s } };
        server.delays.insert(u"/api/albums"_s, 300);
        Fixture f;
        f.setUp(server, server.key);
        f.at(u"albums"_s);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down); // the cursor moves on while the server answers
        f.settle();
        QCOMPARE(f.model.page(), u"rows"_s);
        QCOMPARE(f.model.row(), 4);
        QCOMPARE(f.model.message(), QString());
    }

    void limitsOf50AlbumsAnd20People()
    {
        FakeImmich server;
        for (int i = 0; i < 21; ++i)
            server.people.append({ FakeImmich::uuid(0x100 + i), u"P%1"_s.arg(i) });
        for (int i = 0; i < 51; ++i)
            server.albums.append({ FakeImmich::uuid(0x300 + i), u"A%1"_s.arg(i) });
        server.peoplePageSize = 500;
        Fixture f;
        f.setUp(server, server.key);
        f.at(u"people"_s);
        f.press(Qt::Key_Return);
        f.settle();
        for (int i = 0; i < 21; ++i) {
            f.press(Qt::Key_Return);
            f.press(Qt::Key_Down);
        }
        QCOMPARE(f.model.message(), u"At most 20 people"_s);
        QVERIFY(!f.model.items().at(21).toMap().value(u"selected"_s).toBool());
        while (f.model.item() > 1)
            f.press(Qt::Key_Up);
        f.press(Qt::Key_Return); // taking one off is always allowed
        f.choose(u"P20"_s);
        QVERIFY(f.model.items().at(21).toMap().value(u"selected"_s).toBool());
        f.press(Qt::Key_Back);
        QCOMPARE(f.controller.settings().people().size(), 20);
        f.at(u"albums"_s);
        f.press(Qt::Key_Return);
        f.settle();
        for (int i = 0; i < 51; ++i) {
            f.press(Qt::Key_Return);
            f.press(Qt::Key_Down);
        }
        QCOMPARE(f.model.message(), u"At most 50 albums"_s);
        f.press(Qt::Key_Back);
        QCOMPARE(f.controller.settings().albums().size(), 50);
    }

    void destructiveActionsAskFirstAndDefaultToCancel()
    {
        FakeImmich server;
        Fixture f;
        f.at(u"clear_cache"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"confirm"_s);
        QCOMPARE(f.model.pageTitle(), u"Clear the cache?"_s);
        QCOMPARE(f.model.pageHint(), u"Cancel is selected; choose the other button to go ahead."_s);
        QCOMPARE(f.model.hint(), u"Up/Down: choose   OK: confirm   Back: cancel"_s);
        QCOMPARE(f.labels(), (QStringList { u"Cancel"_s, u"Delete the downloaded pictures"_s }));
        QVERIFY(f.model.items().at(1).toMap().value(u"destructive"_s).toBool());
        QCOMPARE(f.model.item(), 0);
        f.press(Qt::Key_Return); // Cancel
        QCOMPARE(f.cleared, 0);
        QCOMPARE(f.model.page(), u"rows"_s);
        QCOMPARE(f.model.row(), 5);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Back); // Back is Cancel too
        QCOMPARE(f.cleared, 0);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Right); // Left and Right move between the buttons
        QCOMPARE(f.model.item(), 1);
        f.press(Qt::Key_Left);
        QCOMPARE(f.model.item(), 0);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.cleared, 1);
        QCOMPARE(f.model.message(), u"The cache is empty"_s);

        f.controller.execute(R"({"id":"c6","command":"configure","interval":90,"style":"pan"})");
        f.at(u"reset_all"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.pageTitle(), u"Reset every setting?"_s);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.controller.settings(), Settings());
        QCOMPARE(f.model.message(), u"Every setting is back to its default"_s);

        f.at(u"forget_immich"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.message(), u"Immich is not set up"_s);
        QCOMPARE(f.model.page(), u"rows"_s);
        f.setUp(server, server.key);
        f.at(u"source"_s);
        f.press(Qt::Key_Right);
        QCOMPARE(f.controller.settings().source(), u"immich"_s);
        f.at(u"forget_immich"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.pageTitle(), u"Forget Immich?"_s);
        f.press(Qt::Key_Return);
        QVERIFY(f.store.loadSecrets().configured());
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.message(), u"Immich was forgotten"_s);
        QVERIFY(!f.store.loadSecrets().configured());
        QVERIFY(f.store.loadSecrets().immichApiKey.isEmpty());
        QVERIFY(!f.immich.configured());
        QCOMPARE(f.controller.settings().source(), u"scenic"_s);
        // Only a server address: forgotten without changing the source.
        f.at(u"immich_server"_s);
        f.press(Qt::Key_Return);
        QVERIFY(f.model.submitText(server.base().toString()));
        f.at(u"forget_immich"_s);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.value(u"immich_server"_s), u"Not set"_s);
    }

    void forgettingThatCannotBeSavedSaysSo()
    {
        QTemporaryDir temp;
        Fixture f(temp.filePath(u"config"_s));
        f.at(u"immich_server"_s);
        f.press(Qt::Key_Return);
        QVERIFY(f.model.submitText(u"https://immich.example"_s));
        // The folder becomes a file: nothing can be saved there.
        QVERIFY(QDir(temp.filePath(u"config"_s)).removeRecursively());
        QFile blocker(temp.filePath(u"config"_s));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        f.at(u"forget_immich"_s);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.message(), u"The Immich settings could not be saved"_s);
        QCOMPARE(f.value(u"immich_server"_s), u"https://immich.example"_s);
    }

    void previewStartsAmbient()
    {
        Fixture f;
        QSignalSpy started(&f.model, &SettingsController::previewStarted);
        f.at(u"preview"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(started.size(), 1);
        QCOMPARE(f.controller.session(), Session::Manual);
        f.controller.endByInput();
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.locked = true; });
        f.press(Qt::Key_Return);
        QCOMPARE(started.size(), 1);
        QCOMPARE(f.model.message(), u"Ambient cannot start: the session is locked"_s);
    }

    void hintsSayWhatTheKeysDoAndTheDefault()
    {
        Fixture f;
        QCOMPARE(f.model.hint(), u"Up/Down: section   OK or Right: open   Back: close"_s);
        f.at(u"enabled"_s);
        QCOMPARE(
            f.model.hint(), u"OK: on/off   Left/Right: off/on   Back: sections   Default: On"_s);
        f.at(u"style"_s);
        QCOMPARE(f.model.hint(),
            u"Left/Right: change   OK: all choices   Back: sections   Default: Aerial"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.hint(), u"Up/Down: move   OK: choose   Back: cancel"_s);
        f.at(u"interval"_s);
        QCOMPARE(f.model.hint(),
            u"Left/Right: change (hold: faster)   OK: all values   Back: sections   Default: 45 s"_s);
        f.at(u"taken_after"_s);
        QCOMPARE(f.model.hint(), u"OK: change   Left or Back: sections   Default: Any date"_s);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.hint(),
            u"Type on a keyboard   OK: on-screen keyboard   Down: Save   Back: cancel"_s);
        f.at(u"immich_key"_s);
        QCOMPARE(f.model.hint(), u"OK: type it   Left or Back: sections"_s);
    }

    void messageClearsOnEveryPageChange()
    {
        Fixture f;
        f.at(u"enabled"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.message(), u"Saved"_s);
        f.press(Qt::Key_Escape);
        QCOMPARE(f.model.message(), QString());
        f.press(Qt::Key_Return); // the rows again, on the first
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.message(), u"Saved"_s);
        f.press(Qt::Key_Down); // moving within a page keeps it
        QCOMPARE(f.model.message(), u"Saved"_s);
        f.press(Qt::Key_Return); // opens the values
        QCOMPARE(f.model.message(), QString());
    }

    void updatesAreControlledFromAdvanced()
    {
        Fixture f;
        QTRY_COMPARE(f.updates.state(), Updates::State::On);
        QVERIFY(!f.model.updateInfoShown());
        QVariantMap row = f.at(u"auto_update"_s);
        QVERIFY(f.model.updateInfoShown());
        QCOMPARE(row.value(u"value"_s).toString(), u"On"_s);
        QVERIFY(row.value(u"enabled"_s).toBool());
        QCOMPARE(
            f.model.hint(), u"OK: on/off   Left/Right: off/on   Back: sections   Default: On"_s);
        QCOMPARE(f.model.updateInfo(),
            (QVariantList {
                QVariantMap { { u"label"_s, u"Installed"_s }, { u"value"_s, u"0.2.0"_s } },
                QVariantMap { { u"label"_s, u"Staged"_s }, { u"value"_s, u"Nothing"_s } },
                QVariantMap { { u"label"_s, u"Last check"_s }, { u"value"_s, u"Never"_s } } }));
        // Left turns it off, Right on; the same direction again changes nothing.
        f.press(Qt::Key_Left);
        QTRY_COMPARE(f.updates.state(), Updates::State::Off);
        QTRY_COMPARE(f.model.message(), u"The nightly update is off"_s);
        f.systemd.calls.clear();
        f.press(Qt::Key_Left);
        QTest::qWait(50);
        QCOMPARE(f.systemd.calls, QStringList());
        f.press(Qt::Key_Right);
        QTRY_COMPARE(f.updates.state(), Updates::State::On);
        QTRY_COMPARE(f.model.message(), u"The nightly update is on"_s);
        f.systemd.refuse = { u"DisableUnitFiles"_s };
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"systemd refused"_s));
        f.press(Qt::Key_Return);
        QTRY_COMPARE(f.model.message(), u"systemd refused the change"_s);
        f.systemd.refuse.clear();
        // A release waits: the card and Update now say so.
        fake::writeFile(f.temp.filePath(u"update-state.json"_s),
            updateRecordToJson({ u"2026-12-06T04:51:00Z"_s,
                u"v0.3.0 is staged, waiting until nothing is showing"_s, u"v0.3.0"_s,
                QString::fromLatin1(kWaitReason) }));
        row = f.at(u"update_now"_s);
        QCOMPARE(row.value(u"hint"_s).toString(), u"Switches to the staged v0.3.0 now"_s);
        QCOMPARE(f.model.updateInfo().at(1).toMap().value(u"value"_s).toString(),
            u"v0.3.0, waiting until nothing is showing"_s);
        QVERIFY(f.model.updateInfo()
                .at(2)
                .toMap()
                .value(u"value"_s)
                .toString()
                .endsWith(u": v0.3.0 is staged, waiting until nothing is showing"_s));
        f.press(Qt::Key_Return);
        QTRY_COMPARE(f.model.message(), u"Switching to v0.3.0; Ambient restarts"_s);
        QCOMPARE(f.systemd.started().last(), u"StartUnit plasma-ambient-update.service"_s);
        fake::writeFile(f.temp.filePath(u"update-state.json"_s),
            updateRecordToJson({ { }, { }, u"v0.3.0"_s, { } }));
        QCOMPARE(
            f.model.updateInfo().at(1).toMap().value(u"value"_s).toString(), u"v0.3.0, waiting"_s);
        QVERIFY(QFile::remove(f.temp.filePath(u"update-state.json"_s)));
        f.press(Qt::Key_Return);
        QTRY_COMPARE(f.model.message(),
            u"Looking for a newer release; Ambient restarts if one is installed"_s);
        f.systemd.refuse = { u"StartUnit"_s };
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"systemd refused"_s));
        f.press(Qt::Key_Return);
        QTRY_COMPARE(f.model.message(), u"systemd refused the update"_s);
        // A release that was built on this computer.
        fake::writeFile(
            f.temp.filePath(u"releases/0.2.0/share/plasma-ambient/BUILT_HERE"_s), "why\n");
        QCOMPARE(f.model.updateInfo().at(0).toMap().value(u"value"_s).toString(),
            u"0.2.0, built here"_s);
        // Without the timer: the rows say so and do nothing.
        f.systemd.timerState.clear();
        f.updates.refresh();
        QTRY_COMPARE(f.updates.state(), Updates::State::Missing);
        row = f.at(u"auto_update"_s);
        QCOMPARE(row.value(u"value"_s).toString(), u"Not installed"_s);
        QCOMPARE(row.value(u"hint"_s).toString(), u"The update timer is not installed here"_s);
        QVERIFY(!row.value(u"enabled"_s).toBool());
        f.press(Qt::Key_Right);
        QCOMPARE(f.model.message(), u"The nightly update is not installed here"_s);
        f.at(u"update_now"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.message(), u"The nightly update is not installed here"_s);
    }

    void updateStateUnknownAtFirst()
    {
        Fixture f;
        QCOMPARE(f.updates.state(), Updates::State::Unknown);
        QCOMPARE(f.value(u"auto_update"_s), u"Unknown"_s);
        QCOMPARE(f.at(u"auto_update"_s).value(u"hint"_s).toString(),
            u"systemd has not said yet whether the update timer is on"_s);
        // A window that closed before systemd answered: the answer goes nowhere.
        auto model = std::make_unique<SettingsController>(
            f.controller, f.store, f.immich, f.updates, f.hooks());
        QTRY_COMPARE(f.updates.state(), Updates::State::On);
        model->locate(u"update_now"_s);
        model->key(Qt::Key_Return);
        model.reset();
        QTRY_COMPARE(f.systemd.started().size(), 1);
        auto other = std::make_unique<SettingsController>(
            f.controller, f.store, f.immich, f.updates, f.hooks());
        other->locate(u"auto_update"_s);
        other->key(Qt::Key_Return);
        other.reset();
        QTRY_COMPARE(f.updates.state(), Updates::State::Off);
    }

    void nothingIsCutOffAtAnyEdgeMargin_data()
    {
        QTest::addColumn<int>("overscan");
        QTest::newRow("no margin") << 0;
        QTest::newRow("default") << 5;
        QTest::newRow("largest margin") << 10;
    }

    // On every page, at the smallest and the largest edge margin: no text is cut short, the
    // focused item (outline and larger size) is whole inside its list, and the sections stay
    // clear of the message line.
    void nothingIsCutOffAtAnyEdgeMargin()
    {
        QFETCH(int, overscan);
        FakeImmich server;
        server.albums = { { FakeImmich::uuid(0x201),
                              u"Summer holiday at the lake with the whole family, 2024"_s },
            { FakeImmich::uuid(0x202), u"Garden"_s } };
        Fixture f;
        f.setUp(server, server.key);
        f.controller.execute(
            QJsonDocument(QJsonObject { { u"id"_s, u"m"_s }, { u"command"_s, u"configure"_s },
                              { u"motion"_s, u"none"_s }, { u"overscan"_s, overscan } })
                .toJson(QJsonDocument::Compact));
        fake::writeFile(f.temp.filePath(u"update-state.json"_s),
            updateRecordToJson({ u"2026-12-06T04:51:00Z"_s,
                u"v0.3.0 is staged, waiting until nothing is showing"_s, u"v0.3.0"_s,
                QString::fromLatin1(kWaitReason) }));
        SettingsWindow window(f.controller, f.store, f.immich, f.updates, f.hooks());
        QVERIFY(window.open());
        auto *view = qobject_cast<QQuickView *>(window.window());
        view->showNormal();
        view->setGeometry(0, 0, 1920, 1080);
        QVERIFY(QTest::qWaitForWindowExposed(view));
        QTRY_COMPARE(f.updates.state(), Updates::State::On);
        SettingsController &model = *window.model();
        QQuickItem *root = view->rootObject();
        auto *sections = root->findChild<QQuickItem *>(u"settingsSections"_s);
        auto *rows = root->findChild<QQuickItem *>(u"settingsRows"_s);
        auto *items = root->findChild<QQuickItem *>(u"settingsItems"_s);
        auto *message = root->findChild<QQuickItem *>(u"settingsMessage"_s);
        QVERIFY(sections && rows && items && message);
        int checks = 0;
        int focusedChecks = 0; // with a focused item in view
        const auto check = [&](const QString &where) {
            QTest::qWait(30);
            ++checks;
            static const QStringList kept { u"section 1"_s, u"auto_update"_s, u"taken_before"_s,
                u"music_players item 0"_s, u"albums item 1"_s, u"reset_all item 1"_s,
                u"immich_server"_s };
            if (kept.contains(where))
                keep(window,
                    u"margin-%1-%2"_s.arg(overscan).arg(QString(where).replace(u' ', u'-')));
            for (QQuickItem *item : root->findChildren<QQuickItem *>()) {
                if (!item->inherits("QQuickText") || !item->isVisible())
                    continue;
                QVERIFY2(!item->property("truncated").toBool(),
                    qPrintable(where + u": "_s + item->property("text").toString()));
            }
            const QRectF column = sections->mapRectToItem(root, sections->childrenRect());
            QVERIFY2(!sections->isVisible() || column.bottom() <= message->y(), qPrintable(where));
            for (QQuickItem *list : { rows, items }) {
                auto *current = list->property("currentItem").value<QQuickItem *>();
                if (!list->isVisible() || !current || !current->property("focused").toBool())
                    continue;
                ++focusedChecks;
                const QRectF shown = current->mapRectToItem(
                    list, QRectF(0, 0, current->width(), current->height()));
                QVERIFY2(shown.left() >= -0.5 && shown.top() >= -0.5
                        && shown.right() <= list->width() + 0.5
                        && shown.bottom() <= list->height() + 0.5,
                    qPrintable(where
                        + u": focused item %1,%2 %3x%4 outside its list %5x%6"_s.arg(shown.x())
                            .arg(shown.y())
                            .arg(shown.width())
                            .arg(shown.height())
                            .arg(list->width())
                            .arg(list->height())));
            }
        };
        // Every section, and every row of it.
        for (int section = 0; section < model.sections().size(); ++section) {
            check(u"section %1"_s.arg(section));
            model.key(Qt::Key_Right);
            for (int row = 0; row < model.rows().size(); ++row) {
                check(model.rows().at(row).toMap().value(u"key"_s).toString());
                model.key(Qt::Key_Down);
            }
            model.key(Qt::Key_Escape);
            model.key(Qt::Key_Down);
        }
        // Every kind of page, and every item on it.
        const auto walkItems = [&](const QString &where) {
            for (int item = 0; item < model.items().size(); ++item) {
                check(where + u" item %1"_s.arg(item));
                model.key(Qt::Key_Down);
            }
        };
        for (const QString &key : { u"style"_s, u"collection"_s, u"interval"_s, u"idle_timeout"_s,
                 u"overscan"_s, u"clock_position"_s, u"relocate_minutes"_s, u"cache_limit_mb"_s,
                 u"music_players"_s, u"ignored_inhibitors"_s, u"albums"_s, u"reset_all"_s,
                 u"clear_cache"_s, u"forget_immich"_s, u"taken_after"_s }) {
            model.locate(key);
            model.key(Qt::Key_Return);
            QTRY_VERIFY2(!model.busy(), qPrintable(key + u" "_s + model.message()));
            QVERIFY2(model.page() != u"rows"_s, qPrintable(key + u" "_s + model.message()));
            walkItems(key);
            model.key(Qt::Key_Escape);
        }
        for (const QString &key : { u"immich_server"_s, u"immich_key"_s }) {
            model.locate(key);
            model.key(Qt::Key_Return);
            check(key);
            model.key(Qt::Key_Escape);
        }
        model.locate(u"music_players"_s);
        model.key(Qt::Key_Return);
        model.key(Qt::Key_Return);
        check(u"list entry"_s);
        model.key(Qt::Key_Escape);
        // The text entry's field and each of its buttons; then with the on-screen keyboard up
        // (its rectangle simulated): the field, the buttons, the message and the hint bar are
        // whole above it.
        model.locate(u"immich_server"_s);
        model.key(Qt::Key_Return);
        auto *field = root->findChild<QQuickItem *>(u"settingsEntryBox"_s);
        auto *hint = root->findChild<QQuickItem *>(u"settingsHint"_s);
        auto *buttonRow = root->findChild<QQuickItem *>(u"settingsEntryButtons"_s);
        QVERIFY(field && hint && buttonRow);
        QList<QQuickItem *> buttons;
        for (QQuickItem *item : buttonRow->childItems()) {
            if (item->objectName() == u"settingsEntryButton"_s)
                buttons.append(item);
        }
        QCOMPARE(buttons.size(), 3);
        for (int button = 0; button < buttons.size(); ++button) {
            model.key(button == 0 ? Qt::Key_Down : Qt::Key_Right);
            QCOMPARE(model.entryButton(), button);
            check(u"entry button %1"_s.arg(button));
        }
        const auto aboveKeyboard = [&](const QString &where) {
            for (QQuickItem *item : QList<QQuickItem *> { field, message, hint } + buttons) {
                QVERIFY2(item->isVisible(), qPrintable(where));
                const QRectF shown
                    = item->mapRectToItem(root, QRectF(0, 0, item->width(), item->height()));
                QVERIFY2(shown.top() >= -0.5 && shown.left() >= -0.5
                        && shown.right() <= root->width() + 0.5
                        && shown.bottom() <= kKeyboard.top() + 0.5,
                    qPrintable(where
                        + u": %1 at %2,%3 %4x%5 under the keyboard"_s.arg(item->objectName())
                            .arg(shown.x())
                            .arg(shown.y())
                            .arg(shown.width())
                            .arg(shown.height())));
            }
        };
        model.key(Qt::Key_Up);
        model.key(Qt::Key_Return);
        QVERIFY(model.keyboardShown());
        model.setKeyboardRect(kKeyboard);
        check(u"entry keyboard"_s);
        aboveKeyboard(u"entry keyboard"_s);
        keep(window, u"margin-%1-entry-keyboard"_s.arg(overscan), kKeyboard);
        model.edited(u"not an address"_s);
        model.key(Qt::Key_Return);
        QVERIFY(!model.message().isEmpty());
        QVERIFY(model.keyboardShown());
        check(u"entry keyboard refused"_s);
        aboveKeyboard(u"entry keyboard refused"_s);
        model.key(Qt::Key_Escape);
        QVERIFY(!model.keyboardShown());
        QVERIFY(sections->isVisible());
        check(u"entry keyboard hidden"_s);
        model.setKeyboardRect(QRectF());
        model.key(Qt::Key_Escape);
        // The longest messages.
        model.locate(u"update_now"_s);
        model.key(Qt::Key_Return);
        QTRY_VERIFY(!model.message().isEmpty());
        check(u"update now"_s);
        QVERIFY(checks > 80);
        QVERIFY2(focusedChecks > 70, qPrintable(QString::number(focusedChecks)));
    }

    // The picture quality row in the window, focused, at each value (kept with
    // AMBIENT_SCREENSHOTS; run with QT_SCALE_FACTOR=2.25 for the television's scale): the value
    // and the hint fit.
    void pictureQualityRowInTheWindow()
    {
        // A 4K television at 225 % is 1707x960 logical pixels.
        const QSize logical = qEnvironmentVariable("QT_SCALE_FACTOR") == "2.25"_L1
            ? QSize(1707, 960)
            : QSize(1920, 1080);
        Fixture f;
        f.screen = QSize(3840, 2160);
        SettingsWindow window(f.controller, f.store, f.immich, f.updates, f.hooks());
        QVERIFY(window.open());
        auto *view = qobject_cast<QQuickView *>(window.window());
        view->showNormal();
        view->setGeometry(QRect(QPoint(0, 0), logical));
        QVERIFY(QTest::qWaitForWindowExposed(view));
        SettingsController &model = *window.model();
        QVERIFY(model.locate(u"min_resolution"_s));
        auto *rows = view->rootObject()->findChild<QQuickItem *>(u"settingsRows"_s);
        QVERIFY(rows);
        const QList<std::pair<QString, PictureCounts>> values {
            { u"any"_s, { 48, 48, 0, 0, false } },
            { u"hd"_s, { 48, 41, 6, 1, false } },
            { u"4k"_s, { 48, 2, 45, 1, true } },
            { u"screen"_s, { 48, 17, 30, 1, false } },
        };
        for (const auto &[value, counts] : values) {
            while (f.controller.settings().minResolution() != value)
                model.key(Qt::Key_Right);
            f.controller.setPictureCounts(counts);
            QTest::qWait(30);
            auto *current = rows->property("currentItem").value<QQuickItem *>();
            QVERIFY2(current && current->property("focused").toBool(),
                qPrintable(u"%1 %2 %3"_s.arg(rows->property("currentIndex").toInt())
                        .arg(model.row())
                        .arg(model.page())));
            for (QQuickItem *item : current->findChildren<QQuickItem *>()) {
                if (item->inherits("QQuickText") && item->isVisible()) {
                    QVERIFY2(!item->property("truncated").toBool(),
                        qPrintable(value + u": "_s + item->property("text").toString()));
                }
            }
            keep(window, u"quality-"_s + value, { }, logical);
        }
        model.key(Qt::Key_Return);
        QCOMPARE(model.page(), u"choices"_s);
        keep(window, u"quality-choices"_s, { }, logical);
        model.key(Qt::Key_Escape);
        // The shape row, and the motion style with its new value.
        const QList<std::tuple<QString, QString, PictureCounts>> more {
            { u"picture_shape"_s, u"any"_s, { 48, 48, 0, 0, false, 0 } },
            { u"picture_shape"_s, u"panorama"_s, { 48, 5, 0, 0, false, 43 } },
            { u"style"_s, u"panorama"_s, { 48, 5, 0, 0, false, 43 } },
        };
        for (const auto &[key, value, counts] : more) {
            QVERIFY(model.locate(key));
            while (f.controller.settings().toJson().value(key).toString() != value)
                model.key(Qt::Key_Right);
            f.controller.setPictureCounts(counts);
            QTest::qWait(30);
            auto *current = rows->property("currentItem").value<QQuickItem *>();
            QVERIFY(current && current->property("focused").toBool());
            for (QQuickItem *item : current->findChildren<QQuickItem *>()) {
                if (item->inherits("QQuickText") && item->isVisible()) {
                    QVERIFY2(!item->property("truncated").toBool(),
                        qPrintable(value + u": "_s + item->property("text").toString()));
                }
            }
            keep(window, key + u"-"_s + value, { }, logical);
        }
        model.key(Qt::Key_Return);
        keep(window, u"style-choices"_s, { }, logical);
    }

    void connectedIsSaid() { QCOMPARE(connectionMessage(ImmichResult::Ok, { }), u"Connected"_s); }

    void editorsHaveAccessibleLabelsAndKeepSecretsMasked()
    {
        Fixture f;
        SettingsWindow window(f.controller, f.store, f.immich, f.updates, f.hooks());
        QVERIFY(window.open());
        auto *view = qobject_cast<QQuickView *>(window.window());
        QVERIFY(view);
        for (const QString &key : { u"immich_server"_s, u"immich_key"_s }) {
            auto *model = window.model();
            model->locate(key);
            model->key(Qt::Key_Return);
            auto *entry = view->rootObject()->findChild<QQuickItem *>(u"settingsEntry"_s);
            QVERIFY(entry);
            QTRY_VERIFY(entry->hasActiveFocus());
            auto *accessible = QAccessible::queryAccessibleInterface(entry);
            QVERIFY(accessible);
            QCOMPARE(accessible->role(), QAccessible::EditableText);
            QCOMPARE(accessible->text(QAccessible::Name), model->pageTitle());
            QCOMPARE(entry->property("placeholderText").toString(), model->editPlaceholder());
            if (model->editSecret()) {
                QCOMPARE(entry->property("echoMode").toInt(), 2);
                entry->setProperty("text", u"audit-secret"_s);
                QVERIFY(accessible->state().passwordEdit);
                QVERIFY(!accessible->text(QAccessible::Value).contains(u"audit-secret"_s));
            }
            model->key(Qt::Key_Escape);
        }
    }

    void openSettingsCreatesOneWindowAndBackClosesIt()
    {
        Fixture f;
        SettingsWindow window(f.controller, f.store, f.immich, f.updates, f.hooks());
        QSignalSpy open(&window, &SettingsWindow::openChanged);
        QVERIFY(!window.window());
        QVERIFY(!window.grab(f.temp.filePath(u"closed.png"_s)));
        window.setBridgePresent(true); // remembered for the window to come
        QVERIFY(window.open());
        QWindow *first = window.window();
        QVERIFY(first);
        QCOMPARE(window.model()->status().at(2).toMap().value(u"value"_s).toString(), u"Running"_s);
        window.setBridgePresent(false);
        QCOMPARE(
            window.model()->status().at(2).toMap().value(u"value"_s).toString(), u"Not running"_s);
        QVERIFY(window.open());
        QCOMPARE(window.window(), first);
        QCOMPARE(open.size(), 1);
        QVERIFY(window.grab(f.temp.filePath(u"open.png"_s)));
        window.model()->key(Qt::Key_Right); // into the rows
        window.model()->key(Qt::Key_Escape); // to the sections
        QVERIFY(window.window());
        window.model()->key(Qt::Key_Escape);
        QTRY_VERIFY(!window.window());
        QVERIFY(!window.model());
        QCOMPARE(open.size(), 2);
        window.close(); // already closed
        QVERIFY(SettingsWindow::checkView().isEmpty());
    }

    void settingsWindowRefusedWhileLocked()
    {
        Fixture f;
        SettingsWindow window(f.controller, f.store, f.immich, f.updates, f.hooks());
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.locked = true; });
        QVERIFY(!window.open());
        QVERIFY(!window.window());
        QVERIFY(window.screenshots(f.temp.filePath(u"shots"_s)).isEmpty());
    }

    void previewHidesTheWindowUntilAmbientEnds()
    {
        Fixture f;
        SettingsWindow window(f.controller, f.store, f.immich, f.updates, f.hooks());
        QVERIFY(window.open());
        QWindow *view = window.window();
        QVERIFY(QTest::qWaitForWindowExposed(view));
        window.model()->locate(u"preview"_s);
        window.model()->key(Qt::Key_Return);
        QVERIFY(window.previewing());
        QVERIFY(!view->isVisible());
        QCOMPARE(f.controller.state(), u"active"_s);
        f.controller.endByInput();
        QVERIFY(!window.previewing());
        QVERIFY(view->isVisible());
        QVERIFY(QTest::qWaitForWindowExposed(view));
        // A session that ends while the window is not previewing changes nothing.
        f.controller.execute(R"({"id":"s2","command":"start"})");
        f.controller.endByInput();
        QVERIFY(view->isVisible());
        window.close();
        QVERIFY(!window.previewing());
    }

    // With the bridge, Ambient shows only once it has answered: the window stays until then, and
    // stays for good when the preview is stopped before.
    void previewWaitsForTheBridge()
    {
        Fixture f;
        fake::FakeBridge suite;
        QVERIFY(suite.publish());
        suite.holdBegin = true;
        BridgeClient client(QDBusConnection::sessionBus());
        f.controller.useBridge(client);
        SettingsWindow window(f.controller, f.store, f.immich, f.updates, f.hooks());
        QVERIFY(window.open());
        QWindow *view = window.window();
        const auto preview = [&window] {
            window.model()->locate(u"preview"_s);
            window.model()->key(Qt::Key_Return);
        };
        preview();
        QTRY_COMPARE(suite.held(), 1);
        QVERIFY(window.previewing());
        QVERIFY(view->isVisible());
        f.controller.execute(R"({"id":"p1","command":"stop"})");
        QVERIFY(!window.previewing());
        QVERIFY(view->isVisible());
        suite.release();
        QTRY_COMPARE(suite.named(u"End"_s).size(), 1);
        QVERIFY(view->isVisible());
        // An unrelated session leaves the window alone.
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
        QVERIFY(view->isVisible());
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = false; });
        QVERIFY(view->isVisible());

        preview();
        QTRY_COMPARE(suite.held(), 1);
        QVERIFY(view->isVisible());
        suite.release();
        QTRY_VERIFY(!view->isVisible());
        QVERIFY(window.previewing());
        f.controller.endByInput();
        QVERIFY(view->isVisible());
        QVERIFY(!window.previewing());

        // The service stops during a preview: the window does not come back for the moment left.
        suite.holdBegin = false;
        preview();
        QTRY_VERIFY(!view->isVisible());
        bool done = false;
        f.controller.shutdown([&] { done = true; });
        QVERIFY(!view->isVisible());
        QTRY_VERIFY(done);
    }

    // Back while the preview still waits for the bridge: the person left, so Ambient does not
    // appear afterwards, and what the bridge then grants is given back once.
    void closingStopsAPreviewThatWaitsForTheBridge()
    {
        Fixture f;
        fake::FakeBridge suite;
        QVERIFY(suite.publish());
        suite.holdBegin = true;
        BridgeClient client(QDBusConnection::sessionBus());
        f.controller.useBridge(client);
        SettingsWindow window(f.controller, f.store, f.immich, f.updates, f.hooks());
        QSignalSpy shown(&f.controller, &Controller::sessionChanged);
        QVERIFY(window.open());
        window.model()->locate(u"preview"_s);
        window.model()->key(Qt::Key_Return);
        QTRY_COMPARE(suite.held(), 1);
        window.model()->key(Qt::Key_Back); // from the rows to the sections
        QVERIFY(window.previewing());
        window.model()->key(Qt::Key_Back);
        QTRY_VERIFY(!window.window());
        QVERIFY(!window.previewing());
        QCOMPARE(f.controller.session(), Session::None);
        suite.release();
        QTRY_COMPARE(suite.named(u"End"_s).size(), 1);
        QTest::qWait(300);
        QCOMPARE(suite.named(u"End"_s).size(), 1);
        QCOMPARE(f.controller.shown(), Session::None);
        QCOMPARE(shown.size(), 0);
        QVERIFY(!window.window());
    }

    // The scene row opens the browser; a scene's page offers Preview, Use and the offline copy.
    void scenesAreBrowsedAndChosen()
    {
        Fixture f;
        QCOMPARE(f.value(u"scenery"_s), u"Photos"_s);
        QCOMPARE(f.value(u"scene"_s), u"The brook"_s);
        QVERIFY(f.model.hint().contains(u"OK: browse the scenes"_s));
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"scenes"_s);
        QCOMPARE(f.model.item(), 0);
        QCOMPARE(f.model.pageTitle(), u"Motion scenery"_s);
        QVERIFY(f.model.pageHint().contains(u"nothing is kept unless you download it"_s));
        QCOMPARE(f.model.scenes().size(), 3);
        QTRY_VERIFY(f.thumbnails.has(u"brook"_s));
        QVariantList scenes = f.model.scenes();
        QCOMPARE(keysOf(scenes, "id"), (QStringList { u"brook"_s, u"falls"_s, u"huge"_s }));
        QVariantMap brook = scenes.first().toMap();
        QCOMPARE(brook.value(u"label"_s).toString(), u"The brook"_s); // photos are in use
        QCOMPARE(brook.value(u"line"_s).toString(), u"Somewhere · 3 s, 180p, 1 MB"_s);
        QCOMPARE(brook.value(u"attribution"_s).toString(), u"Someone · CC0 · Wikimedia Commons"_s);
        QCOMPARE(brook.value(u"thumbnail"_s).toString(), u"image://scenery/brook?1"_s);
        QCOMPARE(
            scenes.at(1).toMap().value(u"thumbnail"_s).toString(), u"image://scenery/falls?0"_s);
        QCOMPARE(scenes.at(2).toMap().value(u"line"_s).toString(),
            u"Somewhere · 3 s, no copy plays here"_s);

        // A scene no television here decodes: nothing to preview or download.
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"scene"_s);
        QCOMPARE(f.model.pageTitle(), u"The huge"_s);
        QCOMPARE(f.labels(),
            (QStringList { u"Preview"_s, u"Use this scene"_s,
                u"Download for offline use (no copy plays here)"_s }));
        QVERIFY(f.model.hint().contains(u"Back: the list of scenes"_s));
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.message(), u"No copy of this scene plays here"_s);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.message(), u"No copy of this scene plays here"_s);
        QCOMPARE(f.offline.downloading(), QString());

        // Back to the list, the first scene, Use this scene.
        f.press(Qt::Key_Back);
        QCOMPARE(f.model.page(), u"scenes"_s);
        QCOMPARE(f.model.item(), 2);
        f.press(Qt::Key_Up);
        f.press(Qt::Key_Up);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.message(), u"Moving footage: The brook"_s);
        QCOMPARE(f.controller.settings().scenery(), u"motion"_s);
        QCOMPARE(f.controller.settings().scene(), u"brook"_s);
        QCOMPARE(f.labels().at(1), u"In use"_s);
        QCOMPARE(f.model.scenes().first().toMap().value(u"label"_s).toString(),
            u"The brook  (in use)"_s);
        QVERIFY(f.model.scenes().first().toMap().value(u"chosen"_s).toBool());
        f.press(Qt::Key_Back);
        f.press(Qt::Key_Back);
        QCOMPARE(f.model.page(), u"rows"_s);
        QCOMPARE(f.value(u"scenery"_s), u"Moving footage"_s);
    }

    // Preview streams through memory; Back returns to the list without choosing; OK chooses.
    void previewStreamsAndBackDoesNotChoose()
    {
        Fixture f;
        f.at(u"scene"_s);
        f.press(Qt::Key_Return); // the list
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return); // the falls
        f.press(Qt::Key_Return); // Preview
        QCOMPARE(f.model.page(), u"watch"_s);
        QCOMPARE(f.model.pageTitle(), u"The falls"_s);
        QCOMPARE(f.model.message(), u"Streaming; nothing is kept unless you download it"_s);
        QCOMPARE(f.model.watchSource().host(), u"127.0.0.1"_s);
        QCOMPARE(f.relay.streams(), 1);
        QVERIFY(f.model.hint().contains(u"OK: use this scene"_s));
        QVERIFY(!f.press(Qt::Key_Down)); // nothing to move on
        f.press(Qt::Key_Back);
        QCOMPARE(f.model.page(), u"scenes"_s);
        QCOMPARE(f.model.item(), 1);
        QCOMPARE(f.relay.streams(), 0);
        QVERIFY(f.model.watchSource().isEmpty());
        QCOMPARE(f.controller.settings().scenery(), u"photos"_s);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"watch"_s);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"scenes"_s);
        QCOMPARE(f.controller.settings().scene(), u"falls"_s);
        QCOMPARE(f.controller.settings().scenery(), u"motion"_s);
        QCOMPARE(f.relay.streams(), 0);
        // Nothing was kept (test_streamrelay looks at every folder).
        QVERIFY(!QFile::exists(f.offline.directory()));
        QDirIterator files(f.temp.path(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (files.hasNext())
            QVERIFY2(!files.next().endsWith(u".webm"_s), qPrintable(files.filePath()));

        // The player failing, or the stream, ends the preview.
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"watch"_s);
        f.model.watchFailed();
        QCOMPARE(f.model.page(), u"scenes"_s);
        QVERIFY(f.model.message().startsWith(u"The preview cannot play"_s));
        f.model.watchFailed(); // not watching: nothing
        QCOMPARE(f.model.page(), u"scenes"_s);
        f.host.setHandler([](const fake::SeenRequest &) { return fake::Response { 404, "no" }; });
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"watch"_s);
        QTRY_COMPARE(f.model.page(), u"scenes"_s);
        QCOMPARE(f.relay.streams(), 0);
        // A stream that is not the preview's failing changes nothing.
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Return);
        Q_EMIT f.relay.failed(QUrl(u"http://127.0.0.1:1/x.webm"_s));
        QCOMPARE(f.model.page(), u"watch"_s);
    }

    // The window plays the preview (muted, from the relay) where Qt Multimedia is installed.
    void thePreviewPlaysInTheWindow()
    {
        Fixture f;
        SettingsWindow window(f.controller, f.store, f.immich, f.updates, f.hooks());
        QVERIFY(window.open());
        auto *view = qobject_cast<QQuickView *>(window.window());
        QVERIFY(QTest::qWaitForWindowExposed(view));
        SettingsController &model = *window.model();
        model.locate(u"scene"_s);
        model.key(Qt::Key_Return);
        model.key(Qt::Key_Return);
        model.key(Qt::Key_Return);
        QCOMPARE(model.page(), u"watch"_s);
        auto *loader = view->rootObject()->findChild<QQuickItem *>(u"settingsScenePreview"_s);
        QVERIFY(loader);
        QTRY_COMPARE(loader->property("status").toInt(), 1); // Loader.Ready
        auto *preview = loader->property("item").value<QQuickItem *>();
        QCOMPARE(preview->property("source").toUrl(), model.watchSource());
        keep(window, u"scene-preview"_s);
        QTest::qWait(2000);
        QCOMPARE(model.page(), u"watch"_s); // it plays
        QTRY_VERIFY(f.host.count("/tiny.webm") >= 1);
        model.key(Qt::Key_Back);
        QTRY_COMPARE(loader->property("status").toInt(), 0); // unloaded
        QCOMPARE(f.relay.streams(), 0);
        window.close();
    }

    void closingTheWindowEndsThePreview()
    {
        Fixture f;
        {
            SettingsController model(f.controller, f.store, f.immich, f.updates, f.hooks());
            model.locate(u"scene"_s);
            model.key(Qt::Key_Return);
            model.key(Qt::Key_Return);
            model.key(Qt::Key_Return);
            QCOMPARE(model.page(), u"watch"_s);
            QCOMPARE(f.relay.streams(), 1);
        }
        QCOMPARE(f.relay.streams(), 0);
    }

    void aPreviewThatCannotStreamSaysSo()
    {
        Fixture f;
        StreamRelay closed({ u"https://example.org"_s }, 4e9);
        MotionScenery scenery(f.catalogue, closed, f.offline, f.bridge, f.controller, f.clock);
        SettingsHooks hooks = f.hooks();
        hooks.scenery = &scenery;
        SettingsController model(f.controller, f.store, f.immich, f.updates, hooks);
        model.locate(u"scene"_s);
        model.key(Qt::Key_Return);
        model.key(Qt::Key_Return);
        model.key(Qt::Key_Return);
        QCOMPARE(model.page(), u"scene"_s);
        QCOMPARE(model.message(), u"The footage cannot be streamed"_s);
    }

    // "Download for offline use" with its size, its progress, cancelling it, the copy playing
    // in the preview, and removing it.
    void aSceneIsDownloadedForOfflineUse()
    {
        Fixture f;
        f.at(u"scene"_s);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Return); // the brook
        QCOMPARE(f.labels().at(2), u"Download for offline use (1 MB)"_s);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Down);
        QSignalSpy finished(&f.offline, &OfflineStore::finished);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.message(), u"Downloading The brook (1 MB)"_s);
        // Another one waits for this one.
        f.press(Qt::Key_Back);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QVERIFY(f.model.message() == u"Another download is running"_s
            || f.model.message() == u"Downloaded The brook for offline use"_s);
        QVERIFY(finished.size() == 1 || finished.wait(10000));
        QCOMPARE(f.model.message(), u"Downloaded The brook for offline use"_s);
        f.press(Qt::Key_Back);
        f.press(Qt::Key_Up);
        QCOMPARE(f.model.scenes().first().toMap().value(u"line"_s).toString(),
            u"Somewhere · 3 s, 180p, 1 MB · Downloaded"_s);
        QVERIFY(f.model.pageHint().contains(
            u"Downloaded: 1 (1 MB, apart from the space for pictures)"_s));
        f.press(Qt::Key_Return);
        QCOMPARE(f.labels().at(2), u"Remove download (1 MB)"_s);
        // The preview plays the file.
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.message(), u"Playing the offline copy"_s);
        QVERIFY(f.model.watchSource().isLocalFile());
        QCOMPARE(f.relay.streams(), 0);
        f.press(Qt::Key_Back);
        f.press(Qt::Key_Return);
        // Removing asks first.
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"confirm"_s);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.page(), u"scene"_s);
        QCOMPARE(f.model.item(), 2);
        QCOMPARE(f.model.message(), u"The download of The brook was removed"_s);
        QVERIFY(f.offline.scenes().isEmpty());
        QCOMPARE(
            QDir(f.offline.directory()).entryList(QDir::Files), QStringList { u"index.json"_s });
    }

    void aDownloadIsCancelledOrFails()
    {
        Fixture f;
        f.host.setHandler([](const fake::SeenRequest &) {
            return fake::Response { 200, tinyFootage(), { }, 3000 };
        });
        f.at(u"scene"_s);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.labels().at(2), u"Cancel download (1 MB of 1 MB)"_s);
        QVERIFY(f.model.scenes().first().toMap().value(u"line"_s).toString().endsWith(
            u" · Downloading 0 %"_s));
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.message(), u"The download was cancelled"_s);
        QCOMPARE(f.labels().at(2), u"Download for offline use (1 MB)"_s);
        // The host refuses.
        f.host.setHandler([](const fake::SeenRequest &) { return fake::Response { 404, "no" }; });
        f.press(Qt::Key_Return);
        QTRY_COMPARE(f.model.message(), u"The host answered 404"_s);
    }

    void aDownloadThatCannotBeRemovedSaysSo()
    {
        Fixture f;
        QSignalSpy finished(&f.offline, &OfflineStore::finished);
        QString problem;
        QVERIFY(f.offline.download(
            u"brook"_s, f.catalogue.scenes.first().renditions.first(), &problem));
        QVERIFY(finished.wait(10000));
        const QString path = f.offline.filePath(u"brook"_s);
        QVERIFY(QFile::remove(path));
        QVERIFY(QDir().mkpath(path + u"/inside"_s));
        f.at(u"scene"_s);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        f.press(Qt::Key_Down);
        f.press(Qt::Key_Return);
        QCOMPARE(f.model.message(), u"The download could not be removed"_s);
        QVERIFY(QDir(path).removeRecursively());
    }

    void withoutSceneryTheRowSaysSo()
    {
        Fixture f;
        SettingsHooks hooks = f.hooks();
        hooks.scenery = nullptr;
        hooks.thumbnails = nullptr;
        SettingsController model(f.controller, f.store, f.immich, f.updates, hooks);
        model.locate(u"scene"_s);
        QCOMPARE(
            model.rows().at(model.row()).toMap().value(u"value"_s).toString(), u"Not available"_s);
        model.key(Qt::Key_Return);
        QCOMPARE(model.page(), u"rows"_s);
        QCOMPARE(model.message(), u"Motion scenery is not available"_s);
        QVERIFY(model.scenes().isEmpty());
        // Thumbnails are optional.
        hooks = f.hooks();
        hooks.thumbnails = nullptr;
        SettingsController plain(f.controller, f.store, f.immich, f.updates, hooks);
        plain.locate(u"scene"_s);
        plain.key(Qt::Key_Return);
        QCOMPARE(plain.scenes().first().toMap().value(u"thumbnail"_s).toString(),
            u"image://scenery/brook?0"_s);
    }

    void iconsNeverLeaveAHole()
    {
        IconImages icons;
        QSize size;
        // Without any icon theme: a light disc.
        const QString theme = QIcon::themeName();
        const QString fallback = QIcon::fallbackThemeName();
        QIcon::setThemeName(u"no-such-theme"_s);
        QIcon::setFallbackThemeName(u"no-such-theme"_s);
        const QImage disc = icons.requestImage(u"no-such-icon-anywhere"_s, &size, { });
        QIcon::setThemeName(theme);
        QIcon::setFallbackThemeName(fallback);
        QCOMPARE(size, QSize(64, 64));
        QCOMPARE(qAlpha(disc.pixel(0, 0)), 0);
        QVERIFY(qAlpha(disc.pixel(32, 32)) > 0);
        const QImage image = icons.requestImage(u"no-such-icon-anywhere"_s, &size, QSize(96, 96));
        QVERIFY(!image.isNull());
        QCOMPARE(size, QSize(96, 96));
    }

    // The card beside the rows as it is drawn, with what the updater writes: the usual records are
    // whole, and at every edge margin the longest ones, too, end above the hint bar.
    void updateCardInTheWindow_data()
    {
        QTest::addColumn<bool>("built");
        QTest::addColumn<QString>("result");
        const QString misfit = u"they do not fit this system: plasma-ambient: it is for glibc and "
                               u"this system has musl; "
                               "plasma-ambient-service: it is for glibc and this system has musl"_s;
        QTest::newRow("usual") << false << u"Up to date (latest: v0.2.0)"_s;
        QTest::newRow("built-here")
            << true
            << u"Up to date (latest: v0.2.0); built here, because the released programs cannot be used (%1)"_s
                   .arg(misfit);
        QTest::newRow("failed-build")
            << true
            << u"v0.3.0 cannot be installed here: the released programs cannot be used (%1), and the build failed. It is built again only for Update now, plasma-ambient update or a newer release."_s
                   .arg(misfit);
    }

    void updateCardInTheWindow()
    {
        QFETCH(const bool, built);
        QFETCH(const QString, result);
        for (const int overscan : { 0, 5, 10 })
            updateCard(built, result, overscan);
    }

    void screenshotsOfEveryPage()
    {
        Fixture f;
        SettingsWindow window(f.controller, f.store, f.immich, f.updates, f.hooks());
        const QStringList files = window.screenshots(f.temp.filePath(u"shots"_s));
        QCOMPARE(files.size(), 15);
        QVERIFY(files.first().endsWith(u"/01-section-general.png"_s));
        QVERIFY(files.at(4).endsWith(u"/05-section-advanced.png"_s));
        QCOMPARE(QImage(files.last()).size(), QSize(1920, 1080));
        QCOMPARE(window.model()->page(), u"sections"_s);
    }

    // The whole window with key presses only: every section and every row gets the focus (the
    // view shows it), and every setting changes through keys alone.
    void keyOnlyWalkOverEverySection()
    {
        FakeImmich server;
        server.albums = { { FakeImmich::uuid(0x201), u"Holiday"_s } };
        server.people = { { FakeImmich::uuid(0x101), u"Ann"_s } };
        server.tags = { { FakeImmich::uuid(0x301), u"Alps"_s } };
        Fixture f;
        f.bytes = qint64(200) << 20;
        SettingsWindow window(f.controller, f.store, f.immich, f.updates, f.hooks());
        QVERIFY(window.open());
        auto *view = qobject_cast<QQuickView *>(window.window());
        view->showNormal();
        view->setGeometry(0, 0, 1920, 1080);
        QVERIFY(QTest::qWaitForWindowExposed(view));
        SettingsController &model = *window.model();
        QQuickItem *root = view->rootObject();
        auto *sections = root->findChild<QQuickItem *>(u"settingsSections"_s);
        auto *rows = root->findChild<QQuickItem *>(u"settingsRows"_s);
        auto *items = root->findChild<QQuickItem *>(u"settingsItems"_s);
        auto *entry = root->findChild<QQuickItem *>(u"settingsEntry"_s);
        QVERIFY(sections && rows && items && entry);
        QTRY_VERIFY(root->hasActiveFocus());
        const auto key = [view](Qt::Key k) { QTest::keyClick(view, k); };
        // The view's focused delegate is the model's.
        const auto shown = [](QQuickItem *list) {
            auto *item = list->property("currentItem").value<QQuickItem *>();
            return item && item->property("focused").toBool();
        };
        const auto onRow = [&](int index) {
            QTRY_VERIFY(root->hasActiveFocus());
            QCOMPARE(model.page(), u"rows"_s);
            QCOMPARE(model.row(), index);
            QTRY_COMPARE(rows->property("currentIndex").toInt(), index);
            QVERIFY(shown(rows));
        };
        const auto onItem = [&](const QString &page, int index) {
            QTRY_COMPARE(model.page(), page);
            QCOMPARE(model.item(), index);
            QVERIFY(items->isVisible());
            QTRY_COMPARE(items->property("currentIndex").toInt(), index);
            QVERIFY(shown(items));
        };
        auto *scenes = root->findChild<QQuickItem *>(u"settingsScenes"_s);
        QVERIFY(scenes);
        const auto onScene = [&](int index) {
            QTRY_COMPARE(model.page(), u"scenes"_s);
            QCOMPARE(model.item(), index);
            QTRY_VERIFY(scenes->isVisible());
            QTRY_COMPARE(scenes->property("currentIndex").toInt(), index);
            QVERIFY(shown(scenes));
        };
        const auto typeInto = [&](const QString &text) {
            QTRY_VERIFY(entry->hasActiveFocus());
            typeText(view, text);
            key(Qt::Key_Return);
        };
        const auto sectionFocused = [&](int section) {
            QTRY_VERIFY(root->hasActiveFocus());
            QCOMPARE(model.page(), u"sections"_s);
            QCOMPARE(model.section(), section);
            QList<QQuickItem *> delegates;
            for (QQuickItem *child : sections->childItems()) {
                if (child->property("focused").isValid())
                    delegates.append(child);
            }
            QCOMPARE(delegates.size(), model.sections().size());
            for (int i = 0; i < delegates.size(); ++i)
                QCOMPARE(delegates.at(i)->property("focused").toBool(), i == section);
        };
        const QJsonObject before = f.controller.settings().toJson();
        QStringList visited;
        // Opening focuses the first section.
        sectionFocused(0);
        keep(window, u"sections"_s);
        for (int section = 0; section < model.sections().size(); ++section) {
            sectionFocused(section);
            key(Qt::Key_Right);
            for (int index = 0; index < model.rows().size(); ++index) {
                onRow(index);
                const QVariantMap row = model.rows().at(index).toMap();
                const QString name = row.value(u"key"_s).toString();
                const QString kind = row.value(u"kind"_s).toString();
                const QString value = row.value(u"value"_s).toString();
                const auto now = [&] { return model.rows().at(index).toMap().value(u"value"_s); };
                visited.append(name);
                if (index == 0)
                    keep(window, u"section-%1"_s.arg(section));
                if (name == u"auto_update"_s) {
                    // systemd answers later.
                    QTRY_COMPARE(now().toString(), u"On"_s);
                    key(Qt::Key_Return);
                    QTRY_COMPARE(now().toString(), u"Off"_s);
                    QTRY_COMPARE(model.message(), u"The nightly update is off"_s);
                    key(Qt::Key_Right);
                    QTRY_COMPARE(now().toString(), u"On"_s);
                    if (index == 0)
                        keep(window, u"updates"_s);
                } else if (name == u"update_now"_s) {
                    key(Qt::Key_Return);
                    QTRY_COMPARE(f.systemd.started().size(), 2); // the timer, then this
                    QCOMPARE(
                        f.systemd.started().last(), u"StartUnit plasma-ambient-update.service"_s);
                } else if (kind == u"switch"_s) {
                    key(Qt::Key_Return);
                    QVERIFY(now().toString() != value);
                    key(Qt::Key_Return);
                    QCOMPARE(now().toString(), value);
                    key(value == u"On"_s ? Qt::Key_Left : Qt::Key_Right);
                    QVERIFY(now().toString() != value);
                } else if (name == u"source"_s) {
                    // Immich is not set up yet: refused, and set later in the walk.
                    key(Qt::Key_Right);
                    QCOMPARE(model.message(), u"Enter the Immich server and key first"_s);
                } else if (kind == u"choice"_s || kind == u"stepper"_s) {
                    key(Qt::Key_Right);
                    QVERIFY2(now().toString() != value, qPrintable(name));
                    key(Qt::Key_Left);
                    QCOMPARE(now().toString(), value);
                    // OK opens all the values, the default first; the last value is chosen.
                    key(Qt::Key_Return);
                    onItem(u"choices"_s, model.item());
                    QVERIFY(model.items()
                            .first()
                            .toMap()
                            .value(u"label"_s)
                            .toString()
                            .startsWith(u"Default: "_s));
                    if (name == u"style"_s)
                        keep(window, u"choices"_s);
                    const int last = int(model.items().size()) - 1;
                    while (model.item() < last) {
                        key(Qt::Key_Down);
                        onItem(u"choices"_s, model.item());
                    }
                    key(Qt::Key_Return);
                    onRow(index); // restored
                    QVERIFY2(now().toString() != value, qPrintable(name));
                    // Strong set the rows below to its last values; Off gives them others for
                    // their own turn.
                    if (name == u"burn_in_protection"_s)
                        key(Qt::Key_Right);
                } else if (kind == u"text"_s) {
                    // The field has the focus without the on-screen keyboard; OK opens it, its
                    // text and its Enter save.
                    key(Qt::Key_Return);
                    QTRY_VERIFY(entry->hasActiveFocus());
                    QVERIFY(!entry->property("activeFocusOnPress").toBool());
                    QVERIFY(!model.keyboardShown());
                    QVERIFY(model.hint().contains(u"OK: on-screen keyboard"_s));
                    keep(window, u"server"_s);
                    key(Qt::Key_Return);
                    QVERIFY(model.keyboardShown());
                    model.setKeyboardRect(kKeyboard);
                    QVERIFY(entry->hasActiveFocus());
                    commit(entry, server.base().toString());
                    keep(window, u"server-keyboard"_s, kKeyboard);
                    key(Qt::Key_Return);
                    onRow(index);
                    QVERIFY(!model.keyboardShown());
                    model.setKeyboardRect(QRectF());
                    QCOMPARE(model.message(), u"Saved"_s);
                } else if (kind == u"secret"_s) {
                    key(Qt::Key_Return);
                    QTRY_VERIFY(entry->hasActiveFocus());
                    QCOMPARE(entry->property("echoMode").toInt(), 2); // TextInput.Password
                    keep(window, u"secret"_s);
                    typeInto(server.key);
                    onRow(index);
                    // Back from an entry changes nothing.
                    key(Qt::Key_Return);
                    QTRY_VERIFY(entry->hasActiveFocus());
                    typeText(view, u"x"_s);
                    key(Qt::Key_Escape);
                    onRow(index);
                    QCOMPARE(f.store.loadSecrets().immichApiKey, server.key);
                } else if (kind == u"date"_s) {
                    key(Qt::Key_Return);
                    onItem(u"choices"_s, 0);
                    key(Qt::Key_Down);
                    onItem(u"choices"_s, 1);
                    key(Qt::Key_Return);
                    QTRY_VERIFY(entry->hasActiveFocus());
                    if (name == u"taken_after"_s)
                        keep(window, u"date"_s);
                    typeText(view, name == u"taken_after"_s ? u"2020-01-01"_s : u"2025-12-31"_s);
                    // Left and Right move the caret; past the start they do nothing else.
                    for (int i = 0; i < 12; ++i)
                        key(Qt::Key_Left);
                    QCOMPARE(entry->property("cursorPosition").toInt(), 0);
                    QCOMPARE(model.page(), u"entry"_s);
                    key(Qt::Key_Right);
                    QCOMPARE(entry->property("cursorPosition").toInt(), 1);
                    // Down to Save, Right to Clear, Up to the field.
                    key(Qt::Key_Down);
                    QCOMPARE(model.entryButton(), 0);
                    QTRY_VERIFY(root->hasActiveFocus());
                    key(Qt::Key_Right);
                    QCOMPARE(model.entryButton(), 1);
                    key(Qt::Key_Up);
                    QTRY_VERIFY(entry->hasActiveFocus());
                    key(Qt::Key_Down);
                    if (name == u"taken_after"_s)
                        keep(window, u"date-save"_s);
                    key(Qt::Key_Return);
                    onRow(index);
                } else if (kind == u"list"_s) {
                    key(Qt::Key_Return);
                    onItem(u"list"_s, 1);
                    key(Qt::Key_Return);
                    typeInto(u"kodi"_s);
                    QTRY_COMPARE(model.message(), u"Added kodi"_s);
                    onItem(u"list"_s, model.item());
                    if (name == u"music_players"_s)
                        keep(window, u"list"_s);
                    key(Qt::Key_Escape);
                    onRow(index);
                } else if (kind == u"picker"_s) {
                    key(Qt::Key_Return);
                    QTRY_VERIFY(!model.busy());
                    onItem(u"picker"_s, 1);
                    keep(window, name);
                    key(Qt::Key_Return); // marks the first
                    key(Qt::Key_Back); // saves and returns
                    onRow(index);
                } else if (kind == u"scenes"_s) {
                    // The browser: the scenes with their thumbnails; the second one is chosen
                    // from its page, and Back returns to the row.
                    QCOMPARE(value, u"The brook"_s);
                    key(Qt::Key_Return);
                    onScene(0);
                    QTRY_VERIFY(f.thumbnails.has(u"brook"_s));
                    keep(window, u"scenes"_s);
                    key(Qt::Key_Down);
                    onScene(1);
                    key(Qt::Key_Return);
                    onItem(u"scene"_s, 0);
                    keep(window, u"scene"_s);
                    key(Qt::Key_Down);
                    key(Qt::Key_Return);
                    QCOMPARE(model.message(), u"Moving footage: The falls"_s);
                    key(Qt::Key_Back);
                    onScene(1);
                    key(Qt::Key_Back);
                    onRow(index);
                    QCOMPARE(now().toString(), u"The falls"_s);
                } else if (name == u"preview"_s) {
                    key(Qt::Key_Return);
                    QVERIFY(window.previewing());
                    f.controller.endByInput(); // a key on Ambient's own window
                    QTRY_VERIFY(view->isVisible());
                    onRow(index);
                } else if (name == u"test_connection"_s) {
                    key(Qt::Key_Return);
                    QTRY_VERIFY(!model.busy());
                    QCOMPARE(model.message(), u"Connected: 1 albums, 1 people"_s);
                    // Immich is set up now: back to Pictures to make it the source, by keys.
                    key(Qt::Key_Escape);
                    sectionFocused(3);
                    key(Qt::Key_Up);
                    key(Qt::Key_Up);
                    sectionFocused(1);
                    key(Qt::Key_Return);
                    onRow(0);
                    key(Qt::Key_Right);
                    QCOMPARE(f.controller.settings().source(), u"immich"_s);
                    key(Qt::Key_Escape);
                    key(Qt::Key_Down);
                    key(Qt::Key_Down);
                    key(Qt::Key_Right);
                    onRow(0);
                    while (model.row() < index)
                        key(Qt::Key_Down);
                    onRow(index);
                } else {
                    // A confirmation, Cancel focused: OK on it cancels; Down and OK confirms.
                    key(Qt::Key_Return);
                    onItem(u"confirm"_s, 0);
                    keep(window, u"confirm-"_s + name);
                    key(Qt::Key_Return);
                    onRow(index);
                    if (name != u"reset_all"_s) {
                        key(Qt::Key_Return);
                        key(Qt::Key_Down);
                        onItem(u"confirm"_s, 1);
                        key(Qt::Key_Return);
                        onRow(index);
                    }
                }
                key(Qt::Key_Down);
            }
            // Down at the end stays on the last row; Back to the sections, Down to the next.
            onRow(int(model.rows().size()) - 1);
            key(Qt::Key_Back);
            sectionFocused(section);
            key(Qt::Key_Down);
        }
        // Every row was reached, and every setting changed by keys (the source went to Immich and
        // back with "Forget Immich").
        QCOMPARE(visited.size(), 42);
        const QJsonObject after = f.controller.settings().toJson();
        for (const KeySpec &spec : settingKeys()) {
            const QString name = QString::fromLatin1(spec.name);
            if (name != u"source"_s)
                QVERIFY2(after.value(name) != before.value(name), spec.name);
        }
        QCOMPARE(f.cleared, 1);
        QCOMPARE(f.controller.settings().source(), u"scenic"_s); // Immich was forgotten
        // Back from the sections closes the window.
        sectionFocused(4);
        key(Qt::Key_Escape);
        QTRY_VERIFY(!window.window());
    }
};

QTEST_MAIN(TestSettingsController)
#include "test_settingscontroller.moc"
