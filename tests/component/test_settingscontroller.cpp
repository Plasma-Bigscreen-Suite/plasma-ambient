#include "controller.h"
#include "fakeimmich.h"
#include "httpclient.h"
#include "immichclient.h"
#include "settingscontroller.h"
#include "settingsstore.h"
#include "settingswindow.h"
#include "testrandom.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMetaProperty>
#include <QQuickItem>
#include <QQuickView>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;
using fake::FakeImmich;

namespace {

struct Fixture {
    explicit Fixture(const QString &directory = QString())
        : store(directory.isEmpty() ? temp.filePath(u"config"_s) : directory),
          controller(store, u"1.0.0"_s), model(controller, store, immich, hooks())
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
            [this] { return bytes; }, [this] { ++cleared; } };
    }

    QVariantMap row(const QString &key)
    {
        const int index = model.locate(key);
        return model.rows().at(index).toMap();
    }
    QString value(const QString &key) { return row(key).value(u"value"_s).toString(); }
    QString status(int cell) const
    {
        return model.status().at(cell).toMap().value(u"value"_s).toString();
    }
    void step(const QString &key, int delta, bool held = false)
    {
        model.step(model.locate(key), delta, held);
    }
    void activate(const QString &key) { model.activate(model.locate(key)); }
    // Picks the page item named `name`.
    void pick(const QString &name)
    {
        const QVariantList items = model.pickerItems();
        for (int i = 0; i < items.size(); ++i) {
            if (items[i].toMap().value(u"name"_s).toString() == name) {
                model.togglePicked(i);
                return;
            }
        }
        QFAIL(qPrintable(u"no item "_s + name));
    }
    void setUp(const FakeImmich &server, const QString &key)
    {
        activate(u"immich_server"_s);
        QVERIFY(model.submitText(server.base().toString()));
        activate(u"immich_key"_s);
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

// Kept when AMBIENT_SCREENSHOTS names a directory.
void keep(SettingsWindow &window, const QString &name)
{
    const QString directory = qEnvironmentVariable("AMBIENT_SCREENSHOTS");
    if (directory.isEmpty())
        return;
    window.window()->showNormal();
    window.window()->setGeometry(0, 0, 1920, 1080);
    QTest::qWait(400);
    QVERIFY(window.grab(directory + u"/walk-"_s + name + u".png"_s));
}

} // namespace

class TestSettingsController : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void sectionsHoldEveryRow()
    {
        Fixture f;
        QCOMPARE(keysOf(f.model.sections(), "label"),
            (QStringList {
                u"General"_s, u"Pictures"_s, u"On screen"_s, u"Immich"_s, u"Advanced"_s }));
        QCOMPARE(f.model.sections().at(0).toMap().value(u"iconSource"_s).toString(),
            u"image://themeicon/preferences-desktop-screensaver/G"_s);
        QCOMPARE(f.model.section(), 0);
        QCOMPARE(f.model.area(), u"rows"_s);
        const QList<QStringList> expected {
            { u"preview"_s, u"enabled"_s, u"idle_timeout"_s, u"idle_source"_s,
                u"paused_video_timeout"_s },
            { u"source"_s, u"collection"_s, u"style"_s, u"interval"_s },
            { u"show_clock"_s, u"show_date"_s, u"show_music"_s, u"motion"_s, u"overscan"_s },
            { u"immich_server"_s, u"immich_key"_s, u"test_connection"_s, u"albums"_s, u"people"_s,
                u"people_match"_s, u"tags"_s, u"favorites"_s, u"taken_after"_s, u"taken_before"_s,
                u"media"_s, u"expose_photo_details"_s, u"forget_immich"_s },
            { u"cache_limit_mb"_s, u"music_players"_s, u"ignored_inhibitors"_s, u"clear_cache"_s,
                u"reset_all"_s },
        };
        QSignalSpy section(&f.model, &SettingsController::sectionChanged);
        QStringList every;
        for (int i = 0; i < expected.size(); ++i) {
            f.model.selectSection(i);
            QCOMPARE(keysOf(f.model.rows()), expected[i]);
            every += expected[i];
        }
        QCOMPARE(section.size(), 4);
        f.model.selectSection(4); // already open
        f.model.selectSection(9); // no such section
        f.model.selectSection(-1);
        QCOMPARE(section.size(), 4);
        // Every key of the settings is a row: nothing is only in the file.
        for (const KeySpec &spec : settingKeys())
            QVERIFY2(every.contains(QString::fromLatin1(spec.name)), spec.name);
        QCOMPARE(f.model.locate(u"nothing"_s), -1);
    }

    void rowsReflectSettings()
    {
        Fixture f;
        QCOMPARE(f.value(u"enabled"_s), u"On"_s);
        QCOMPARE(f.value(u"source"_s), u"Scenic collections"_s);
        QCOMPARE(f.value(u"collection"_s), u"Everything"_s);
        QCOMPARE(f.value(u"style"_s), u"Ken Burns"_s);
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
        const QVariantMap interval = f.row(u"interval"_s);
        QCOMPARE(interval.value(u"label"_s).toString(), u"Each picture for"_s);
        QCOMPARE(interval.value(u"kind"_s).toString(), u"number"_s);
        QVERIFY(interval.value(u"adjustable"_s).toBool());
        QCOMPARE(interval.value(u"help"_s).toString(),
            u"How long one picture stays before the next (default: 45 s)"_s);
        QVERIFY(!f.row(u"albums"_s).value(u"adjustable"_s).toBool());
        QCOMPARE(f.row(u"immich_key"_s).value(u"kind"_s).toString(), u"secret"_s);
        // A change from elsewhere (configure over the bus) shows.
        QSignalSpy changed(&f.model, &SettingsController::rowsChanged);
        f.controller.execute(R"({"id":"c1","command":"configure","interval":90,
            "idle_timeout":5400,"albums":["a1","a2"],"cache_limit_mb":512,
            "paused_video_timeout":0,"taken_after":"2024-06-30","overscan":2})");
        QVERIFY(changed.size() >= 1);
        QCOMPARE(f.value(u"interval"_s), u"1 min 30 s"_s);
        QCOMPARE(f.value(u"idle_timeout"_s), u"1 h 30 min"_s);
        QCOMPARE(f.value(u"albums"_s), u"2 chosen"_s);
        QCOMPARE(f.value(u"cache_limit_mb"_s), u"512 MB"_s);
        QCOMPARE(f.value(u"paused_video_timeout"_s), u"Not at all"_s);
        QCOMPARE(f.value(u"taken_after"_s), u"2024-06-30"_s);
        QCOMPARE(f.model.safeArea(), 0.02);
        QCOMPARE(f.model.moveDuration(), 150);
        f.step(u"motion"_s, 1);
        QCOMPARE(f.model.moveDuration(), 0);
    }

    void statusCard()
    {
        FakeImmich server;
        Fixture f;
        QCOMPARE(keysOf(f.model.status(), "label"),
            (QStringList { u"Version"_s, u"Ambient"_s, u"Home Assistant bridge"_s, u"Immich"_s,
                u"Pictures kept"_s }));
        QCOMPARE(f.status(0), u"1.0.0"_s);
        QCOMPARE(f.status(1), u"Running"_s);
        QCOMPARE(f.status(2), u"Not running"_s);
        QCOMPARE(f.status(3), u"Not set up"_s);
        QCOMPARE(f.status(4), u"0 MB of 1 GB"_s);
        f.model.setBridgePresent(true);
        QCOMPARE(f.status(2), u"Running"_s);
        f.bytes = qint64(300) << 20;
        QCOMPARE(f.status(4), u"300 MB of 1 GB"_s);
        QSignalSpy changed(&f.model, &SettingsController::rowsChanged);
        f.controller.execute(R"({"id":"s1","command":"start"})");
        QVERIFY(!changed.isEmpty());
        QCOMPARE(f.status(1), u"Showing pictures"_s);
        f.setUp(server, server.key);
        QCOMPARE(f.status(3), u"Not connected yet"_s);
        f.activate(u"test_connection"_s);
        f.settle();
        QCOMPARE(f.status(3), u"Connected"_s);
    }

    void stepsApplyThroughTheSameValidation()
    {
        Fixture f;
        f.step(u"enabled"_s, 1);
        QCOMPARE(f.value(u"enabled"_s), u"Off"_s);
        QVERIFY(!f.store.load({ u"all"_s }).enabled());
        f.activate(u"enabled"_s); // OK on a switch switches it
        QCOMPARE(f.value(u"enabled"_s), u"On"_s);
        f.step(u"interval"_s, 1);
        QCOMPARE(f.controller.settings().interval(), 60);
        f.step(u"interval"_s, -1);
        f.step(u"interval"_s, -1);
        QCOMPARE(f.controller.settings().interval(), 30);
        // Between two steps: the next one up or down.
        f.controller.execute(R"({"id":"c2","command":"configure","interval":50})");
        f.step(u"interval"_s, -1);
        QCOMPARE(f.controller.settings().interval(), 45);
        f.controller.execute(R"({"id":"c2b","command":"configure","interval":50})");
        f.step(u"interval"_s, 1);
        QCOMPARE(f.controller.settings().interval(), 60);
        // Held down, numbers speed up: one preset per press for four repeats, then two.
        f.controller.execute(R"({"id":"c2c","command":"configure","interval":5})");
        f.step(u"interval"_s, 1);
        for (int i = 0; i < 4; ++i)
            f.step(u"interval"_s, 1, true);
        QCOMPARE(f.controller.settings().interval(), 45);
        f.step(u"interval"_s, 1, true);
        QCOMPARE(f.controller.settings().interval(), 90);
        f.step(u"interval"_s, -1); // released: one again
        QCOMPARE(f.controller.settings().interval(), 60);
        // At the ends nothing moves.
        f.controller.execute(R"({"id":"c3","command":"configure","interval":3600})");
        f.step(u"interval"_s, 1);
        QCOMPARE(f.controller.settings().interval(), 3600);
        f.controller.execute(R"({"id":"c4","command":"configure","interval":5})");
        f.step(u"interval"_s, -1);
        QCOMPARE(f.controller.settings().interval(), 5);
        f.step(u"cache_limit_mb"_s, 1);
        QCOMPARE(f.value(u"cache_limit_mb"_s), u"2 GB"_s);
        f.step(u"idle_timeout"_s, 1);
        QCOMPARE(f.controller.settings().idleTimeout(), 600);
        f.step(u"paused_video_timeout"_s, -1);
        QCOMPARE(f.controller.settings().pausedVideoTimeout(), 120);
        f.step(u"overscan"_s, 1);
        QCOMPARE(f.controller.settings().overscan(), 6);
        // Choices wrap around.
        f.step(u"style"_s, -1);
        QCOMPARE(f.controller.settings().style(), u"still"_s);
        f.step(u"style"_s, 1);
        QCOMPARE(f.controller.settings().style(), u"kenburns"_s);
        f.step(u"collection"_s, 1);
        QVERIFY(f.controller.settings().collection() != u"all"_s);
        f.step(u"media"_s, 1);
        QCOMPARE(f.value(u"media"_s), u"Videos"_s);
        // A key otherwise only the settings file sets, applied at once.
        f.step(u"idle_source"_s, 1);
        QCOMPARE(f.controller.settings().idleSource(), u"input_only"_s);
        QCOMPARE(f.store.load({ u"all"_s }).idleSource(), u"input_only"_s);
        // Immich cannot be chosen before it is set up.
        f.step(u"source"_s, 1);
        QCOMPARE(f.controller.settings().source(), u"scenic"_s);
        QCOMPARE(f.model.message(), u"Enter the Immich server and key first"_s);
        // Right on a row with no value does nothing; Left goes back to the sections.
        f.step(u"albums"_s, 1);
        QCOMPARE(f.value(u"albums"_s), u"All"_s);
        QCOMPARE(f.model.area(), u"rows"_s);
        f.step(u"albums"_s, -1);
        QCOMPARE(f.model.area(), u"sections"_s);
        f.model.enterRows();
        QCOMPARE(f.model.area(), u"rows"_s);
        f.model.step(99, 1);
        f.model.activate(99);
        QCOMPARE(f.model.area(), u"rows"_s);
    }

    void choicePagesPickAndReset()
    {
        Fixture f;
        QSignalSpy area(&f.model, &SettingsController::areaChanged);
        f.activate(u"style"_s);
        QCOMPARE(f.model.area(), u"page"_s);
        QCOMPARE(f.model.picker(), u"style"_s);
        QCOMPARE(f.model.title(), u"Motion style"_s);
        QCOMPARE(f.model.pageHelp(), u"How each picture moves while it shows"_s);
        QVERIFY(!f.model.pickerMulti());
        QCOMPARE(keysOf(f.model.pickerItems(), "name"),
            (QStringList { u"Ken Burns"_s, u"Pan"_s, u"Cross-fade"_s, u"Still"_s,
                u"Reset to default (Ken Burns)"_s }));
        QCOMPARE(f.model.pickerIndex(), 0);
        f.pick(u"Pan"_s);
        QCOMPARE(f.model.area(), u"rows"_s);
        QCOMPARE(f.controller.settings().style(), u"pan"_s);
        f.activate(u"style"_s);
        QCOMPARE(f.model.pickerIndex(), 1); // the cursor starts on the value in use
        f.pick(u"Reset to default (Ken Burns)"_s);
        QCOMPARE(f.controller.settings().style(), u"kenburns"_s);
        QCOMPARE(f.model.message(), u"Motion style: back to the default"_s);
        // Numbers list their steps.
        f.activate(u"overscan"_s);
        QCOMPARE(f.model.pickerItems().size(), 12);
        f.pick(u"0 %"_s);
        QCOMPARE(f.controller.settings().overscan(), 0);
        f.activate(u"collection"_s);
        f.pick(u"Forests"_s);
        QCOMPARE(f.value(u"collection"_s), u"Forests"_s);
        // Back leaves a page without a change.
        f.activate(u"interval"_s);
        f.model.back();
        QCOMPARE(f.model.area(), u"rows"_s);
        QCOMPARE(f.controller.settings().interval(), 45);
        // Nothing open: picking does nothing.
        f.model.togglePicked(0);
        f.activate(u"interval"_s);
        f.model.togglePicked(-1);
        f.model.togglePicked(40);
        QCOMPARE(f.model.area(), u"page"_s);
        QVERIFY(area.size() >= 8);
    }

    void datesAndNamesAreEditedAndValidated()
    {
        Fixture f;
        f.activate(u"taken_after"_s);
        QCOMPARE(keysOf(f.model.pickerItems(), "name"),
            (QStringList { u"Change…"_s, u"Reset to default (Any date)"_s }));
        f.pick(u"Change…"_s);
        QCOMPARE(f.model.area(), u"edit"_s);
        QCOMPARE(f.model.editing(), u"taken_after"_s);
        QCOMPARE(f.model.title(), u"Taken after"_s);
        QCOMPARE(f.model.pageHelp(), u"Only photos taken on or after this date"_s);
        QCOMPARE(f.model.editText(), QString());
        QCOMPARE(f.model.editPlaceholder(), u"2024-06-30, or empty for any date"_s);
        QVERIFY(f.model.editHints() & Qt::ImhPreferNumbers);
        QVERIFY(!f.model.editSecret());
        // The validation of `configure` refuses it, says why, and the edit stays open.
        QVERIFY(!f.model.submitText(u"2024-02-30"_s));
        QCOMPARE(f.model.message(), u"taken_after must be a date such as 2024-06-30, or null"_s);
        QCOMPARE(f.model.area(), u"edit"_s);
        QVERIFY(f.model.submitText(u" 2024-06-01 "_s));
        QCOMPARE(f.controller.settings().takenAfter(), u"2024-06-01"_s);
        QCOMPARE(f.model.area(), u"rows"_s);
        // Later than "taken before" is refused as a whole.
        f.activate(u"taken_before"_s);
        f.pick(u"Change…"_s);
        QVERIFY(!f.model.submitText(u"2024-01-01"_s));
        QCOMPARE(f.model.message(), u"taken_after is later than taken_before"_s);
        QVERIFY(f.model.submitText(u"2024-12-31"_s));
        f.activate(u"taken_after"_s);
        f.pick(u"Change…"_s);
        QCOMPARE(f.model.editText(), u"2024-06-01"_s);
        QVERIFY(f.model.submitText(QString())); // empty: any date
        QVERIFY(f.controller.settings().takenAfter().isEmpty());
        f.activate(u"taken_before"_s);
        f.pick(u"Reset to default (Any date)"_s);
        QVERIFY(f.controller.settings().takenBefore().isEmpty());

        f.activate(u"music_players"_s);
        f.pick(u"Change…"_s);
        QVERIFY(f.model.editText().startsWith(u"sendspin, spotify, mpd"_s));
        QCOMPARE(f.model.editPlaceholder(), u"Names separated by commas"_s);
        QVERIFY(f.model.editHints() & Qt::ImhPreferLowercase);
        QVERIFY(!f.model.submitText(u"spotify, not/valid"_s));
        QCOMPARE(f.model.message(), u"music_players has an item that is not valid"_s);
        QVERIFY(f.model.submitText(u"spotify, , mpd"_s));
        QCOMPARE(f.controller.settings().musicPlayers(), (QStringList { u"spotify"_s, u"mpd"_s }));
        f.activate(u"ignored_inhibitors"_s);
        f.pick(u"Change…"_s);
        QVERIFY(f.model.submitText(QString()));
        QVERIFY(f.controller.settings().ignoredInhibitors().isEmpty());
        QCOMPARE(f.value(u"ignored_inhibitors"_s), u"None"_s);
        f.activate(u"music_players"_s);
        f.pick(u"Reset to default (13 names)"_s);
        QCOMPARE(f.controller.settings().musicPlayers().size(), 13);
        // The bus still cannot set what only the television sets.
        const QJsonObject reply = QJsonDocument::fromJson(
            f.controller.execute(R"({"id":"r1","command":"configure","music_players":["x"]})"))
                                      .object();
        QVERIFY(!reply.value(u"ok"_s).toBool());
        // Nothing edited: nothing to submit.
        QVERIFY(!f.model.submitText(u"x"_s));
        QCOMPARE(f.model.editText(), QString());
        QCOMPARE(f.model.editPlaceholder(), QString());
    }

    void unsavedChangeSaysSo()
    {
        QTemporaryDir temp;
        QFile blocker(temp.filePath(u"file"_s));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        Fixture f(temp.filePath(u"file/config"_s));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"cannot create"_s));
        f.step(u"enabled"_s, 1);
        QCOMPARE(f.model.message(), u"The settings could not be saved"_s);
        QCOMPARE(f.value(u"enabled"_s), u"On"_s);
        f.activate(u"immich_server"_s);
        QVERIFY(!f.model.submitText(u"https://immich.example"_s));
        QCOMPARE(f.model.message(), u"The Immich settings could not be saved"_s);
        QCOMPARE(f.model.editing(), u"immich_server"_s);
        f.model.back();
        // A confirmed reset that cannot be saved changes nothing.
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"cannot create"_s));
        f.activate(u"reset_all"_s);
        f.model.togglePicked(1);
        QCOMPARE(f.model.message(), u"The settings could not be saved"_s);
    }

    void invalidServerAddressIsRefusedWithAMessage()
    {
        Fixture f;
        f.activate(u"immich_server"_s);
        QCOMPARE(f.model.area(), u"edit"_s);
        QCOMPARE(f.model.editText(), QString());
        QCOMPARE(f.model.editPlaceholder(), u"https://photos.example.org"_s);
        QVERIFY(f.model.editHints() & Qt::ImhUrlCharactersOnly);
        QVERIFY(!f.model.submitText(u"ftp://immich.example"_s));
        QVERIFY(f.model.message().contains(u"http://"_s));
        QCOMPARE(f.model.editing(), u"immich_server"_s);
        QVERIFY(f.model.submitText(u" https://immich.example:2283/api/ "_s));
        QCOMPARE(f.model.editing(), QString());
        QCOMPARE(f.model.message(), u"Saved"_s);
        QCOMPARE(f.value(u"immich_server"_s), u"https://immich.example:2283"_s);
        QCOMPARE(f.store.loadSecrets().immichUrl, u"https://immich.example:2283"_s);
        QCOMPARE(f.applied.size(), 1);
        f.activate(u"immich_server"_s);
        QCOMPARE(f.model.editText(), u"https://immich.example:2283"_s);
        // Back leaves the edit unchanged.
        f.model.back();
        QCOMPARE(f.model.area(), u"rows"_s);
        QCOMPARE(f.applied.size(), 1);
        // An empty address forgets the server.
        f.activate(u"immich_server"_s);
        QVERIFY(f.model.submitText(QString()));
        QCOMPARE(f.value(u"immich_server"_s), u"Not set"_s);
    }

    void keyIsWriteOnly()
    {
        const QString key = u"secret-key-123"_s;
        Fixture f;
        f.activate(u"immich_key"_s);
        QCOMPARE(f.model.editing(), u"immich_key"_s);
        QVERIFY(f.model.editSecret());
        QCOMPARE(f.model.editPlaceholder(), u"API key"_s);
        QVERIFY(f.model.editHints() & Qt::ImhSensitiveData);
        QVERIFY(f.model.editHints() & Qt::ImhHiddenText);
        QVERIFY(!f.model.submitText(u"two words"_s));
        QVERIFY(!f.model.submitText(QString(513, u'k')));
        QCOMPARE(f.model.message(), u"That is not an API key"_s);
        QVERIFY(f.model.submitText(key));
        QCOMPARE(f.store.loadSecrets().immichApiKey, key);
        f.activate(u"immich_key"_s);
        // Nothing the view can read holds it: no property, no row, not the edit's text.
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
        f.activate(u"immich_key"_s);
        QVERIFY(f.model.submitText(QString()));
        QCOMPARE(f.value(u"immich_key"_s), u"Not set"_s);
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
        f.activate(u"test_connection"_s);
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
        f.activate(u"albums"_s);
        QCOMPARE(f.model.picker(), QString());
        QCOMPARE(f.model.message(), u"Enter the server and the key first"_s);
        f.setUp(server, server.key);
        // An album the server no longer lists stays chosen.
        const QString gone = FakeImmich::uuid(0x2ff);
        f.controller.execute(
            (u"{\"id\":\"c5\",\"command\":\"configure\",\"albums\":[\""_s + gone + u"\"]}"_s)
                .toUtf8());
        f.activate(u"albums"_s);
        f.settle();
        QCOMPARE(f.model.picker(), u"albums"_s);
        QVERIFY(f.model.pickerMulti());
        QCOMPARE(f.model.pickerIndex(), 0);
        QCOMPARE(f.model.title(), u"Albums"_s);
        QCOMPARE(keysOf(f.model.pickerItems(), "name"),
            (QStringList { u"Holiday"_s, u"Garden"_s, u"Reset to default (All)"_s }));
        QCOMPARE(f.model.pickerItems()[0].toMap().value(u"selected"_s).toBool(), false);
        f.model.togglePicked(1);
        QVERIFY(f.model.pickerItems()[1].toMap().value(u"selected"_s).toBool());
        f.model.back();
        QCOMPARE(f.model.picker(), QString());
        QCOMPARE(f.controller.settings().albums(), (QStringList { FakeImmich::uuid(0x202), gone }));
        QCOMPARE(f.value(u"albums"_s), u"2 chosen"_s);
        // Reset clears the choice, the unlisted one too.
        f.activate(u"albums"_s);
        f.settle();
        f.pick(u"Reset to default (All)"_s);
        QVERIFY(f.controller.settings().albums().isEmpty());

        f.activate(u"people"_s);
        f.settle();
        QCOMPARE(f.model.picker(), u"people"_s);
        f.model.togglePicked(0);
        f.model.togglePicked(0); // and off again
        f.model.togglePicked(1);
        f.model.back();
        QCOMPARE(f.controller.settings().people(), QStringList { FakeImmich::uuid(0x102) });

        f.activate(u"tags"_s);
        f.settle();
        QCOMPARE(keysOf(f.model.pickerItems(), "name"),
            (QStringList { u"Places/Alps"_s, u"Reset to default (Any)"_s }));
        f.model.togglePicked(0);
        f.model.back();
        QCOMPARE(f.controller.settings().tags(), QStringList { FakeImmich::uuid(0x301) });
        QCOMPARE(f.value(u"tags"_s), u"1 chosen"_s);

        // Pickers the key may not read.
        server.permissions.remove(u"tag.read"_s);
        f.activate(u"tags"_s);
        f.settle();
        QCOMPARE(f.model.picker(), QString());
        QCOMPARE(f.model.message(), u"The key lacks the permission tag.read"_s);
        server.permissions.remove(u"person.read"_s);
        f.activate(u"people"_s);
        f.settle();
        QCOMPARE(f.model.message(), u"The key lacks the permission person.read"_s);
        server.permissions.remove(u"album.read"_s);
        f.activate(u"albums"_s);
        f.settle();
        QCOMPARE(f.model.message(), u"The key lacks the permission album.read"_s);

        // Now Immich can be the source.
        f.step(u"source"_s, 1);
        QCOMPARE(f.controller.settings().source(), u"immich"_s);
        f.step(u"people_match"_s, 1);
        QCOMPARE(f.value(u"people_match"_s), u"All of them"_s);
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
        f.activate(u"people"_s);
        f.settle();
        for (int i = 0; i < 21; ++i)
            f.model.togglePicked(i);
        QCOMPARE(f.model.message(), u"At most 20 people"_s);
        QVERIFY(!f.model.pickerItems()[20].toMap().value(u"selected"_s).toBool());
        f.model.togglePicked(0); // taking one off is always allowed
        f.model.togglePicked(20);
        QVERIFY(f.model.pickerItems()[20].toMap().value(u"selected"_s).toBool());
        f.model.back();
        QCOMPARE(f.controller.settings().people().size(), 20);
        f.activate(u"albums"_s);
        f.settle();
        for (int i = 0; i < 51; ++i)
            f.model.togglePicked(i);
        QCOMPARE(f.model.message(), u"At most 50 albums"_s);
        f.model.back();
        QCOMPARE(f.controller.settings().albums().size(), 50);
    }

    void destructiveActionsAskFirstAndDefaultToCancel()
    {
        FakeImmich server;
        Fixture f;
        f.activate(u"clear_cache"_s);
        QCOMPARE(f.model.area(), u"page"_s);
        QCOMPARE(f.model.picker(), u"confirm"_s);
        QCOMPARE(f.model.title(), u"Clear the cache?"_s);
        QVERIFY(f.model.pageHelp().startsWith(u"Deletes the downloaded pictures"_s));
        QCOMPARE(keysOf(f.model.pickerItems(), "name"),
            (QStringList { u"Cancel"_s, u"Delete the downloaded pictures"_s }));
        QCOMPARE(f.model.pickerIndex(), 0);
        f.model.togglePicked(0); // Cancel
        QCOMPARE(f.cleared, 0);
        QCOMPARE(f.model.area(), u"rows"_s);
        f.activate(u"clear_cache"_s);
        f.model.back(); // Back is Cancel too
        QCOMPARE(f.cleared, 0);
        f.activate(u"clear_cache"_s);
        f.model.togglePicked(1);
        QCOMPARE(f.cleared, 1);
        QCOMPARE(f.model.message(), u"The cache is empty"_s);

        f.controller.execute(R"({"id":"c6","command":"configure","interval":90,"style":"pan"})");
        f.activate(u"reset_all"_s);
        QCOMPARE(f.model.title(), u"Reset all settings?"_s);
        f.model.togglePicked(1);
        QCOMPARE(f.controller.settings(), Settings());
        QCOMPARE(f.model.message(), u"Every setting is back to its default"_s);

        f.activate(u"forget_immich"_s);
        QCOMPARE(f.model.message(), u"Immich is not set up"_s);
        QCOMPARE(f.model.area(), u"rows"_s);
        f.setUp(server, server.key);
        f.step(u"source"_s, 1);
        QCOMPARE(f.controller.settings().source(), u"immich"_s);
        f.activate(u"forget_immich"_s);
        QCOMPARE(f.model.title(), u"Forget Immich?"_s);
        f.model.togglePicked(0);
        QVERIFY(f.store.loadSecrets().configured());
        f.activate(u"forget_immich"_s);
        f.model.togglePicked(1);
        QCOMPARE(f.model.message(), u"Immich was forgotten"_s);
        QVERIFY(!f.store.loadSecrets().configured());
        QVERIFY(f.store.loadSecrets().immichApiKey.isEmpty());
        QVERIFY(!f.immich.configured());
        QCOMPARE(f.controller.settings().source(), u"scenic"_s);
        // Only a server address: forgotten without changing the source.
        f.activate(u"immich_server"_s);
        QVERIFY(f.model.submitText(server.base().toString()));
        f.activate(u"forget_immich"_s);
        f.model.togglePicked(1);
        QCOMPARE(f.value(u"immich_server"_s), u"Not set"_s);
    }

    void previewStartsAmbient()
    {
        Fixture f;
        QSignalSpy started(&f.model, &SettingsController::previewStarted);
        f.activate(u"preview"_s);
        QCOMPARE(started.size(), 1);
        QCOMPARE(f.controller.session(), Session::Manual);
        f.controller.endByInput();
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.locked = true; });
        f.activate(u"preview"_s);
        QCOMPARE(started.size(), 1);
        QCOMPARE(f.model.message(), u"Ambient cannot start: the session is locked"_s);
    }

    void hintsSayWhatTheKeysDo()
    {
        Fixture f;
        const auto actions = [&f] { return keysOf(f.model.hints(), "action"); };
        QCOMPARE(keysOf(f.model.hints()), (QStringList { u"OK"_s, u"Back"_s }));
        QCOMPARE(actions(), (QStringList { u"Preview now"_s, u"Sections"_s }));
        f.model.setRow(1);
        QCOMPARE(actions(), (QStringList { u"Change"_s, u"Switch"_s, u"Sections"_s }));
        f.model.setRow(2);
        QCOMPARE(actions(), (QStringList { u"Change"_s, u"All choices"_s, u"Sections"_s }));
        f.model.selectSection(3);
        QCOMPARE(actions(), (QStringList { u"Change"_s, u"Sections"_s })); // the server
        f.model.setRow(3);
        QCOMPARE(actions(), (QStringList { u"Choose"_s, u"Sections"_s })); // albums
        f.model.setRow(0);
        f.model.activate(0);
        QCOMPARE(actions(), (QStringList { u"Save"_s, u"Cancel"_s }));
        f.model.back();
        f.model.back();
        QCOMPARE(f.model.area(), u"sections"_s);
        QCOMPARE(actions(), (QStringList { u"Move"_s, u"Open"_s, u"Close"_s }));
        QSignalSpy close(&f.model, &SettingsController::closeRequested);
        f.model.back();
        QCOMPARE(close.size(), 1);
        f.model.enterRows();
        f.activate(u"style"_s);
        QCOMPARE(actions(), (QStringList { u"Move"_s, u"Choose"_s, u"Cancel"_s }));
        f.model.back();
        FakeImmich server;
        server.albums = { { FakeImmich::uuid(0x201), u"Holiday"_s } };
        f.setUp(server, server.key);
        f.activate(u"albums"_s);
        f.settle();
        QCOMPARE(actions(), (QStringList { u"Move"_s, u"Mark"_s, u"Save and return"_s }));
    }

    void connectedIsSaid() { QCOMPARE(connectionMessage(ImmichResult::Ok, { }), u"Connected"_s); }

    void openSettingsCreatesOneWindowAndBackClosesIt()
    {
        Fixture f;
        SettingsWindow window(f.controller, f.store, f.immich, f.hooks());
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
        window.model()->back(); // to the sections
        QVERIFY(window.window());
        window.model()->back();
        QTRY_VERIFY(!window.window());
        QVERIFY(!window.model());
        QCOMPARE(open.size(), 2);
        window.close(); // already closed
        QVERIFY(SettingsWindow::checkView().isEmpty());
    }

    void settingsWindowRefusedWhileLocked()
    {
        Fixture f;
        SettingsWindow window(f.controller, f.store, f.immich, f.hooks());
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.locked = true; });
        QVERIFY(!window.open());
        QVERIFY(!window.window());
        QVERIFY(window.screenshots(f.temp.filePath(u"shots"_s)).isEmpty());
    }

    void previewHidesTheWindowUntilAmbientEnds()
    {
        Fixture f;
        SettingsWindow window(f.controller, f.store, f.immich, f.hooks());
        QVERIFY(window.open());
        QWindow *view = window.window();
        QVERIFY(QTest::qWaitForWindowExposed(view));
        window.model()->activate(window.model()->locate(u"preview"_s));
        QVERIFY(window.previewing());
        QVERIFY(!view->isVisible());
        QCOMPARE(f.controller.state(), u"active"_s);
        // A session that ends while the window is not previewing changes nothing.
        f.controller.endByInput();
        QVERIFY(!window.previewing());
        QVERIFY(view->isVisible());
        QVERIFY(QTest::qWaitForWindowExposed(view));
        f.controller.execute(R"({"id":"s2","command":"start"})");
        f.controller.endByInput();
        QVERIFY(view->isVisible());
        window.close();
        QVERIFY(!window.previewing());
    }

    void themeIconsFallBackToALetter()
    {
        ThemeIconProvider provider;
        QSize size;
        const QImage image = provider.requestImage(u"no-such-icon-anywhere/G"_s, &size, { });
        QCOMPARE(size, QSize(48, 48));
        // The letter's square: the corner is clear, the middle is painted.
        QCOMPARE(qAlpha(image.pixel(0, 0)), 0);
        QVERIFY(qAlpha(image.pixel(24, 4)) > 0);
        provider.requestImage(u"preferences-desktop-screensaver/G"_s, &size, QSize(96, 96));
        QCOMPARE(size, QSize(96, 96));
    }

    void screenshotsOfEveryPage()
    {
        Fixture f;
        SettingsWindow window(f.controller, f.store, f.immich, f.hooks());
        const QStringList files = window.screenshots(f.temp.filePath(u"shots"_s));
        QCOMPARE(files.size(), 11);
        QCOMPARE(QImage(files.last()).size(), QSize(1920, 1080));
        QCOMPARE(window.model()->area(), u"rows"_s);
    }

    // The whole window with key presses only: every row of every section gets the focus, and
    // every setting changes through keys alone.
    void keyOnlyWalkOverEverySection()
    {
        FakeImmich server;
        server.albums = { { FakeImmich::uuid(0x201), u"Holiday"_s } };
        server.people = { { FakeImmich::uuid(0x101), u"Ann"_s } };
        server.tags = { { FakeImmich::uuid(0x301), u"Alps"_s } };
        Fixture f;
        f.bytes = qint64(200) << 20;
        SettingsWindow window(f.controller, f.store, f.immich, f.hooks());
        QVERIFY(window.open());
        auto *view = qobject_cast<QQuickView *>(window.window());
        view->showNormal();
        view->setGeometry(0, 0, 1920, 1080);
        QVERIFY(QTest::qWaitForWindowExposed(view));
        SettingsController &model = *window.model();
        QQuickItem *root = view->rootObject();
        auto *sections = root->findChild<QQuickItem *>(u"settingsSections"_s);
        auto *rows = root->findChild<QQuickItem *>(u"settingsRows"_s);
        auto *picker = root->findChild<QQuickItem *>(u"settingsPicker"_s);
        auto *entry = root->findChild<QQuickItem *>(u"settingsEntry"_s);
        QVERIFY(sections && rows && picker && entry);
        // Opening focuses the first row of the first section.
        QTRY_VERIFY(rows->hasActiveFocus());
        QCOMPARE(rows->property("currentIndex").toInt(), 0);
        const QJsonObject before = f.controller.settings().toJson();
        QStringList changed;
        QStringList visited;
        const auto key = [view](Qt::Key k) { QTest::keyClick(view, k); };
        const auto current
            = [&] { return model.rows().at(rows->property("currentIndex").toInt()).toMap(); };
        const auto pickNamed = [&](const QString &name) {
            QTRY_VERIFY(picker->hasActiveFocus());
            const QVariantList items = model.pickerItems();
            int target = 0;
            while (items[target].toMap().value(u"name"_s).toString() != name)
                ++target;
            while (picker->property("currentIndex").toInt() < target)
                key(Qt::Key_Down);
            key(Qt::Key_Return);
        };
        const auto typeInto = [&](const QString &text) {
            QTRY_VERIFY(entry->hasActiveFocus());
            // The entry starts from the value; the keyboard's backspace clears it.
            for (qsizetype i = model.editText().size(); i > 0; --i)
                key(Qt::Key_Backspace);
            typeText(view, text);
            key(Qt::Key_Return);
            QTRY_COMPARE(model.area() + u" "_s + model.message(), u"rows Saved"_s);
            QTRY_VERIFY(rows->hasActiveFocus());
        };
        for (int section = 0; section < model.sections().size(); ++section) {
            QCOMPARE(model.section(), section);
            keep(window, u"section-%1"_s.arg(section));
            for (int index = 0; index < model.rows().size(); ++index) {
                QTRY_VERIFY(rows->hasActiveFocus());
                QCOMPARE(rows->property("currentIndex").toInt(), index);
                const QVariantMap row = current();
                const QString name = row.value(u"key"_s).toString();
                const QString kind = row.value(u"kind"_s).toString();
                visited.append(name);
                const QString value = row.value(u"value"_s).toString();
                if (kind == u"toggle"_s) {
                    key(Qt::Key_Return);
                    QVERIFY(current().value(u"value"_s).toString() != value);
                    key(Qt::Key_Left);
                    QCOMPARE(current().value(u"value"_s).toString(), value);
                    key(Qt::Key_Right);
                } else if (name == u"source"_s) {
                    // Immich is not set up yet: refused, and set later in the walk.
                    key(Qt::Key_Right);
                    QCOMPARE(model.message(), u"Enter the Immich server and key first"_s);
                } else if (kind == u"choice"_s || kind == u"number"_s) {
                    key(Qt::Key_Right);
                    const QString moved = current().value(u"value"_s).toString();
                    QVERIFY2(moved != value, qPrintable(name));
                    key(Qt::Key_Left);
                    QCOMPARE(current().value(u"value"_s).toString(), value);
                    // OK opens all the choices; the last value is picked.
                    key(Qt::Key_Return);
                    QTRY_VERIFY(picker->hasActiveFocus());
                    if (name == u"style"_s)
                        keep(window, u"page-choice"_s);
                    const int last = int(model.pickerItems().size()) - 2;
                    while (picker->property("currentIndex").toInt() < last)
                        key(Qt::Key_Down);
                    key(Qt::Key_Return);
                    QTRY_VERIFY(rows->hasActiveFocus());
                    QCOMPARE(rows->property("currentIndex").toInt(), index); // restored
                    if (name == u"motion"_s) {
                        // None: keep it moving for the rest of the walk.
                        key(Qt::Key_Return);
                        pickNamed(u"Full"_s);
                    }
                } else if (kind == u"text"_s) {
                    key(Qt::Key_Return);
                    typeInto(server.base().toString());
                } else if (kind == u"secret"_s) {
                    key(Qt::Key_Return);
                    QTRY_VERIFY(entry->hasActiveFocus());
                    QCOMPARE(entry->property("echoMode").toInt(), 2); // TextInput.Password
                    keep(window, u"page-secret"_s);
                    typeText(view, server.key);
                    key(Qt::Key_Return);
                    QTRY_VERIFY(rows->hasActiveFocus());
                    // Back from an edit changes nothing.
                    key(Qt::Key_Return);
                    QTRY_VERIFY(entry->hasActiveFocus());
                    typeText(view, u"x"_s);
                    key(Qt::Key_Escape);
                    QTRY_VERIFY(rows->hasActiveFocus());
                    QCOMPARE(f.store.loadSecrets().immichApiKey, server.key);
                } else if (kind == u"date"_s) {
                    key(Qt::Key_Return);
                    pickNamed(u"Change…"_s);
                    typeInto(name == u"taken_after"_s ? u"2020-01-01"_s : u"2025-12-31"_s);
                } else if (kind == u"names"_s) {
                    key(Qt::Key_Return);
                    pickNamed(u"Change…"_s);
                    typeInto(u"elisa, mpd"_s);
                } else if (kind == u"picker"_s) {
                    key(Qt::Key_Return);
                    QTRY_VERIFY(picker->hasActiveFocus());
                    keep(window, u"page-"_s + name);
                    key(Qt::Key_Return); // marks the first
                    key(Qt::Key_Back); // saves and returns
                    QTRY_VERIFY(rows->hasActiveFocus());
                } else if (name == u"preview"_s) {
                    key(Qt::Key_Return);
                    QVERIFY(window.previewing());
                    f.controller.endByInput(); // a key on Ambient's own window
                    QTRY_VERIFY(view->isVisible());
                    QTRY_VERIFY(rows->hasActiveFocus());
                } else if (name == u"test_connection"_s) {
                    key(Qt::Key_Return);
                    QTRY_VERIFY(!model.busy());
                    QCOMPARE(model.message(), u"Connected: 1 albums, 1 people"_s);
                    // Immich is set up now: back to Pictures to make it the source, by keys.
                    key(Qt::Key_Escape);
                    QTRY_VERIFY(sections->hasActiveFocus());
                    key(Qt::Key_Up);
                    key(Qt::Key_Up);
                    QCOMPARE(model.section(), 1);
                    key(Qt::Key_Right);
                    QTRY_VERIFY(rows->hasActiveFocus());
                    key(Qt::Key_Right);
                    QCOMPARE(f.controller.settings().source(), u"immich"_s);
                    key(Qt::Key_Escape);
                    QTRY_VERIFY(sections->hasActiveFocus());
                    key(Qt::Key_Down);
                    key(Qt::Key_Down);
                    key(Qt::Key_Return);
                    QTRY_VERIFY(rows->hasActiveFocus());
                    while (rows->property("currentIndex").toInt() < index)
                        key(Qt::Key_Down);
                } else {
                    // A confirmation: OK on its first item cancels; Down and OK confirms.
                    key(Qt::Key_Return);
                    QTRY_VERIFY(picker->hasActiveFocus());
                    QCOMPARE(picker->property("currentIndex").toInt(), 0);
                    keep(window, u"confirm-"_s + name);
                    key(Qt::Key_Return);
                    QTRY_VERIFY(rows->hasActiveFocus());
                    if (name != u"reset_all"_s) {
                        key(Qt::Key_Return);
                        key(Qt::Key_Down);
                        key(Qt::Key_Return);
                        QTRY_VERIFY(rows->hasActiveFocus());
                    }
                }
                key(Qt::Key_Down);
            }
            // Down at the end stays on the last row; Back to the sections, Down to the next.
            QCOMPARE(rows->property("currentIndex").toInt(), int(model.rows().size()) - 1);
            key(Qt::Key_Back);
            QTRY_VERIFY(sections->hasActiveFocus());
            if (section == 0)
                keep(window, u"sections"_s);
            key(Qt::Key_Down);
            key(Qt::Key_Return);
        }
        // Every row was reached, and every setting changed by keys (the source went to Immich and
        // back with "Forget Immich").
        QCOMPARE(visited.size(), 32);
        const QJsonObject after = f.controller.settings().toJson();
        for (auto it = before.begin(); it != before.end(); ++it) {
            if (after.value(it.key()) != it.value())
                changed.append(it.key());
        }
        for (const KeySpec &spec : settingKeys()) {
            const QString name = QString::fromLatin1(spec.name);
            if (name != u"source"_s)
                QVERIFY2(changed.contains(name), spec.name);
        }
        QCOMPARE(f.cleared, 1);
        QCOMPARE(f.controller.settings().source(), u"scenic"_s); // Immich was forgotten
        // Back from the sections closes the window.
        QTRY_VERIFY(rows->hasActiveFocus());
        key(Qt::Key_Escape);
        key(Qt::Key_Escape);
        QTRY_VERIFY(!window.window());
    }
};

QTEST_MAIN(TestSettingsController)
#include "test_settingscontroller.moc"
