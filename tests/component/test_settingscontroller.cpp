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

enum Row {
    Enabled,
    Source,
    CollectionRow,
    Style,
    Interval,
    IdleTimeout,
    Clock,
    Date,
    Music,
    MotionRow,
    Cache,
    Server,
    Key,
    Test,
    Albums,
    People,
    PeopleMatch,
    Favorites,
    MediaRow,
};

struct Fixture {
    explicit Fixture(const QString &directory = QString())
        : store(directory.isEmpty() ? temp.filePath(u"config"_s) : directory),
          controller(store, u"1.0.0"_s),
          model(controller, store, immich, [this](const Secrets &secrets) {
              applied.append(secrets);
              QString problem;
              const QUrl url = normaliseServerUrl(secrets.immichUrl, &problem);
              immich.setServer(url, secrets.immichApiKey);
          })
    {
    }

    QString value(int row) const
    {
        return model.rows().at(row).toMap().value(u"value"_s).toString();
    }
    void setUp(const FakeImmich &server, const QString &key)
    {
        model.activate(Server);
        QVERIFY(model.submitText(server.base().toString()));
        model.activate(Key);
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
    SettingsController model;
};

void typeText(QWindow *window, const QString &text)
{
    for (const QChar c : text)
        QTest::keyClick(window, c.toLatin1());
}

} // namespace

class TestSettingsController : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void rowsReflectSettings()
    {
        Fixture f;
        QCOMPARE(f.model.rows().size(), 19);
        QCOMPARE(f.value(Enabled), u"On"_s);
        QCOMPARE(f.value(Source), u"Scenic collections"_s);
        QCOMPARE(f.value(CollectionRow), u"Everything"_s);
        QCOMPARE(f.value(Style), u"Ken Burns"_s);
        QCOMPARE(f.value(Interval), u"45 s"_s);
        QCOMPARE(f.value(IdleTimeout), u"5 min"_s);
        QCOMPARE(f.value(Clock), u"On"_s);
        QCOMPARE(f.value(MotionRow), u"Full"_s);
        QCOMPARE(f.value(Cache), u"1 GB"_s);
        QCOMPARE(f.value(Server), u"Not set"_s);
        QCOMPARE(f.value(Key), u"Not set"_s);
        QCOMPARE(f.value(Test), QString());
        QCOMPARE(f.value(Albums), u"All"_s);
        QCOMPARE(f.value(People), u"Anyone"_s);
        QCOMPARE(f.value(PeopleMatch), u"Any of them"_s);
        QCOMPARE(f.value(Favorites), u"Off"_s);
        QCOMPARE(f.value(MediaRow), u"Photos"_s);
        QCOMPARE(f.model.rows().at(Key).toMap().value(u"kind"_s).toString(), u"secret"_s);
        // A change from elsewhere (configure over the bus) shows.
        QSignalSpy changed(&f.model, &SettingsController::rowsChanged);
        f.controller.execute(R"({"id":"c1","command":"configure","interval":90,
            "idle_timeout":5400,"albums":["a1","a2"],"cache_limit_mb":512})");
        QVERIFY(changed.size() >= 1);
        QCOMPARE(f.value(Interval), u"1 min 30 s"_s);
        QCOMPARE(f.value(IdleTimeout), u"1 h 30 min"_s);
        QCOMPARE(f.value(Albums), u"2 chosen"_s);
        QCOMPARE(f.value(Cache), u"512 MB"_s);
    }

    void changeAppliesThroughTheSameValidation()
    {
        Fixture f;
        f.model.step(Enabled, 1);
        QCOMPARE(f.value(Enabled), u"Off"_s);
        QVERIFY(!f.store.load({ u"all"_s }).enabled());
        f.model.activate(Enabled); // Enter on a toggle changes it too
        QCOMPARE(f.value(Enabled), u"On"_s);
        f.model.step(Interval, 1);
        QCOMPARE(f.controller.settings().interval(), 60);
        f.model.step(Interval, -1);
        f.model.step(Interval, -1);
        QCOMPARE(f.controller.settings().interval(), 30);
        // Between two steps: the next one up or down.
        f.controller.execute(R"({"id":"c2","command":"configure","interval":50})");
        f.model.step(Interval, -1);
        QCOMPARE(f.controller.settings().interval(), 45);
        // At the ends nothing moves.
        f.controller.execute(R"({"id":"c3","command":"configure","interval":3600})");
        f.model.step(Interval, 1);
        QCOMPARE(f.controller.settings().interval(), 3600);
        f.controller.execute(R"({"id":"c4","command":"configure","interval":5})");
        f.model.step(Interval, -1);
        QCOMPARE(f.controller.settings().interval(), 5);
        f.model.step(Cache, 1);
        QCOMPARE(f.value(Cache), u"2 GB"_s);
        f.model.step(IdleTimeout, 1);
        QCOMPARE(f.controller.settings().idleTimeout(), 600);
        // Choices wrap around.
        f.model.step(Style, -1);
        QCOMPARE(f.controller.settings().style(), u"still"_s);
        f.model.step(Style, 1);
        QCOMPARE(f.controller.settings().style(), u"kenburns"_s);
        f.model.step(CollectionRow, 1);
        QVERIFY(f.controller.settings().collection() != u"all"_s);
        f.model.step(MediaRow, 1);
        QCOMPARE(f.value(MediaRow), u"Videos"_s);
        // Immich cannot be chosen before it is set up.
        f.model.step(Source, 1);
        QCOMPARE(f.controller.settings().source(), u"scenic"_s);
        QCOMPARE(f.model.message(), u"Enter the Immich server and key first"_s);
        // Rows that do not exist, and rows Left/Right do not change.
        f.model.step(99, 1);
        f.model.step(-1, 1);
        f.model.activate(99);
        f.model.step(Albums, 1);
        QCOMPARE(f.value(Albums), u"All"_s);
    }

    void unsavedChangeSaysSo()
    {
        QTemporaryDir temp;
        QFile blocker(temp.filePath(u"file"_s));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        Fixture f(temp.filePath(u"file/config"_s));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"cannot create"_s));
        f.model.step(Enabled, 1);
        QCOMPARE(f.model.message(), u"The settings could not be saved"_s);
        QCOMPARE(f.value(Enabled), u"On"_s);
        f.model.activate(Server);
        QVERIFY(!f.model.submitText(u"https://immich.example"_s));
        QCOMPARE(f.model.message(), u"The Immich settings could not be saved"_s);
        QCOMPARE(f.model.editing(), u"immich_server"_s);
    }

    void invalidServerAddressIsRefusedWithAMessage()
    {
        Fixture f;
        QVERIFY(!f.model.submitText(u"https://x"_s)); // nothing is being edited
        QSignalSpy editing(&f.model, &SettingsController::editingChanged);
        f.model.activate(Server);
        QCOMPARE(f.model.editing(), u"immich_server"_s);
        QCOMPARE(f.model.editText(), QString());
        QVERIFY(!f.model.submitText(u"ftp://immich.example"_s));
        QVERIFY(f.model.message().contains(u"http://"_s));
        QCOMPARE(f.model.editing(), u"immich_server"_s);
        QVERIFY(f.model.submitText(u" https://immich.example:2283/api/ "_s));
        QCOMPARE(f.model.editing(), QString());
        QCOMPARE(f.model.message(), u"Saved"_s);
        QCOMPARE(f.value(Server), u"https://immich.example:2283"_s);
        QCOMPARE(f.store.loadSecrets().immichUrl, u"https://immich.example:2283"_s);
        QCOMPARE(f.applied.size(), 1);
        f.model.activate(Server);
        QCOMPARE(f.model.editText(), u"https://immich.example:2283"_s);
        // Back leaves the edit unchanged.
        f.model.back();
        QCOMPARE(f.model.editing(), QString());
        QCOMPARE(editing.size(), 4);
        // An empty address forgets the server.
        f.model.activate(Server);
        QVERIFY(f.model.submitText(QString()));
        QCOMPARE(f.value(Server), u"Not set"_s);
    }

    void keyIsWriteOnly()
    {
        const QString key = u"secret-key-123"_s;
        Fixture f;
        f.model.activate(Key);
        QCOMPARE(f.model.editing(), u"immich_key"_s);
        QVERIFY(!f.model.submitText(u"two words"_s));
        QVERIFY(!f.model.submitText(QString(513, u'k')));
        QCOMPARE(f.model.message(), u"That is not an API key"_s);
        QVERIFY(f.model.submitText(key));
        QCOMPARE(f.store.loadSecrets().immichApiKey, key);
        f.model.activate(Key);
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
        QCOMPARE(f.value(Key), u"••••••••"_s);
        // An empty key forgets it.
        QVERIFY(f.model.submitText(QString()));
        QCOMPARE(f.value(Key), u"Not set"_s);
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
        f.model.activate(Test);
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
        Fixture f;
        // Not set up: no picker.
        f.model.activate(Albums);
        QCOMPARE(f.model.picker(), QString());
        QCOMPARE(f.model.message(), u"Enter the server and the key first"_s);
        f.setUp(server, server.key);
        // An album the server no longer lists stays chosen.
        const QString gone = FakeImmich::uuid(0x2ff);
        f.controller.execute(
            (u"{\"id\":\"c5\",\"command\":\"configure\",\"albums\":[\""_s + gone + u"\"]}"_s)
                .toUtf8());
        f.model.activate(Albums);
        f.settle();
        QCOMPARE(f.model.picker(), u"albums"_s);
        const QVariantList items = f.model.pickerItems();
        QCOMPARE(items.size(), 2);
        QCOMPARE(items[0].toMap().value(u"name"_s).toString(), u"Holiday"_s);
        QCOMPARE(items[0].toMap().value(u"selected"_s).toBool(), false);
        f.model.togglePicked(1);
        f.model.togglePicked(7); // nothing there
        QVERIFY(f.model.pickerItems()[1].toMap().value(u"selected"_s).toBool());
        f.model.back();
        QCOMPARE(f.model.picker(), QString());
        QCOMPARE(f.controller.settings().albums(), (QStringList { FakeImmich::uuid(0x202), gone }));
        QCOMPARE(f.value(Albums), u"2 chosen"_s);

        f.model.activate(People);
        f.settle();
        QCOMPARE(f.model.picker(), u"people"_s);
        f.model.togglePicked(0);
        f.model.togglePicked(0); // and off again
        f.model.togglePicked(1);
        f.model.back();
        QCOMPARE(f.controller.settings().people(), QStringList { FakeImmich::uuid(0x102) });
        f.model.togglePicked(0); // no picker open
        QCOMPARE(f.controller.settings().people(), QStringList { FakeImmich::uuid(0x102) });

        // A picker the key may not read.
        server.permissions.remove(u"person.read"_s);
        f.model.activate(People);
        f.settle();
        QCOMPARE(f.model.picker(), QString());
        QCOMPARE(f.model.message(), u"The key lacks the permission person.read"_s);
        server.permissions.remove(u"album.read"_s);
        f.model.activate(Albums);
        f.settle();
        QCOMPARE(f.model.message(), u"The key lacks the permission album.read"_s);

        // Now Immich can be the source.
        f.model.step(Source, 1);
        QCOMPARE(f.controller.settings().source(), u"immich"_s);
        f.model.step(PeopleMatch, 1);
        QCOMPARE(f.value(PeopleMatch), u"All of them"_s);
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
        f.model.activate(People);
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
        f.model.activate(Albums);
        f.settle();
        for (int i = 0; i < 51; ++i)
            f.model.togglePicked(i);
        QCOMPARE(f.model.message(), u"At most 50 albums"_s);
        f.model.back();
        QCOMPARE(f.controller.settings().albums().size(), 50);
    }

    void connectedIsSaid() { QCOMPARE(connectionMessage(ImmichResult::Ok, { }), u"Connected"_s); }

    void openSettingsCreatesOneWindowAndBackClosesIt()
    {
        QTemporaryDir temp;
        SettingsStore store(temp.path());
        Controller controller(store, u"1.0.0"_s);
        HttpClient http;
        ImmichClient immich(http, ambient::test::seeded(1));
        SettingsWindow window(controller, store, immich, [](const Secrets &) { });
        QSignalSpy open(&window, &SettingsWindow::openChanged);
        QVERIFY(!window.window());
        QVERIFY(window.open());
        QWindow *first = window.window();
        QVERIFY(first);
        QVERIFY(window.open());
        QCOMPARE(window.window(), first);
        QCOMPARE(open.size(), 1);
        window.model()->back();
        QTRY_VERIFY(!window.window());
        QVERIFY(!window.model());
        QCOMPARE(open.size(), 2);
        window.close(); // already closed
        QVERIFY(SettingsWindow::checkView().isEmpty());
    }

    void settingsWindowRefusedWhileLocked()
    {
        QTemporaryDir temp;
        SettingsStore store(temp.path());
        Controller controller(store, u"1.0.0"_s);
        HttpClient http;
        ImmichClient immich(http, ambient::test::seeded(1));
        SettingsWindow window(controller, store, immich, [](const Secrets &) { });
        controller.updateInputs([](PolicyInputs &inputs) { inputs.locked = true; });
        QVERIFY(!window.open());
        QVERIFY(!window.window());
    }

    void keyNavigationOverTheWholeList()
    {
        FakeImmich server;
        server.albums = { { FakeImmich::uuid(0x201), u"Holiday"_s } };
        QTemporaryDir temp;
        SettingsStore store(temp.path());
        Controller controller(store, u"1.0.0"_s);
        HttpClient http;
        ImmichClient immich(http, ambient::test::seeded(1));
        SettingsWindow window(controller, store, immich, [&immich](const Secrets &secrets) {
            QString problem;
            immich.setServer(normaliseServerUrl(secrets.immichUrl, &problem), secrets.immichApiKey);
        });
        QVERIFY(window.open());
        auto *view = qobject_cast<QQuickView *>(window.window());
        QVERIFY(QTest::qWaitForWindowExposed(view));
        auto *rows = view->rootObject()->findChild<QQuickItem *>(u"settingsRows"_s);
        QVERIFY(rows);
        QTRY_VERIFY(rows->hasActiveFocus());
        // Down to the end and back up.
        for (int i = 0; i < 25; ++i)
            QTest::keyClick(view, Qt::Key_Down);
        QCOMPARE(rows->property("currentIndex").toInt(), MediaRow);
        for (int i = 0; i < 25; ++i)
            QTest::keyClick(view, Qt::Key_Up);
        QCOMPARE(rows->property("currentIndex").toInt(), Enabled);
        // Left and Right change; Enter on a toggle too.
        QTest::keyClick(view, Qt::Key_Right);
        QVERIFY(!controller.settings().enabled());
        QTest::keyClick(view, Qt::Key_Return);
        QVERIFY(controller.settings().enabled());
        for (int i = 0; i < Interval; ++i)
            QTest::keyClick(view, Qt::Key_Down);
        QTest::keyClick(view, Qt::Key_Left);
        QCOMPARE(controller.settings().interval(), 30);
        // The cursor stays where it was.
        QCOMPARE(rows->property("currentIndex").toInt(), Interval);
        // The server and the key through the text entry.
        for (int i = Interval; i < Server; ++i)
            QTest::keyClick(view, Qt::Key_Down);
        QTest::keyClick(view, Qt::Key_Return);
        auto *entry = view->rootObject()->findChild<QQuickItem *>(u"settingsEntry"_s);
        QTRY_VERIFY(entry->hasActiveFocus());
        typeText(view, server.base().toString());
        QTest::keyClick(view, Qt::Key_Return);
        QTRY_VERIFY(!entry->isVisible());
        QCOMPARE(store.loadSecrets().immichUrl, server.base().toString());
        QTest::keyClick(view, Qt::Key_Down);
        QTest::keyClick(view, Qt::Key_Return);
        QTRY_VERIFY(entry->hasActiveFocus());
        typeText(view, server.key);
        QTest::keyClick(view, Qt::Key_Return);
        QTRY_VERIFY(!entry->isVisible());
        // Back from an edit changes nothing.
        QTest::keyClick(view, Qt::Key_Return);
        QTRY_VERIFY(entry->hasActiveFocus());
        QTest::keyClick(view, Qt::Key_Escape);
        QTRY_VERIFY(!entry->isVisible());
        QCOMPARE(store.loadSecrets().immichApiKey, server.key);
        // The album picker.
        QTest::keyClick(view, Qt::Key_Down);
        QTest::keyClick(view, Qt::Key_Down);
        QTest::keyClick(view, Qt::Key_Return);
        auto *picker = view->rootObject()->findChild<QQuickItem *>(u"settingsPicker"_s);
        QTRY_VERIFY(picker->hasActiveFocus());
        QTest::keyClick(view, Qt::Key_Return);
        QTest::keyClick(view, Qt::Key_Back);
        QTRY_VERIFY(rows->hasActiveFocus());
        QCOMPARE(controller.settings().albums(), QStringList { FakeImmich::uuid(0x201) });
        // Back at the top closes.
        QTest::keyClick(view, Qt::Key_Escape);
        QTRY_VERIFY(!window.window());
    }
};

QTEST_MAIN(TestSettingsController)
#include "test_settingscontroller.moc"
