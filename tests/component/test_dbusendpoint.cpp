#include "ambientwindow.h"
#include "app.h"
#include "controller.h"
#include "dbusendpoint.h"
#include "fakebridge.h"
#include "fakeimmich.h"
#include "fakescreensaver.h"
#include "fakesystemd.h"
#include "immichclient.h"
#include "mediacache.h"
#include "settingscontroller.h"
#include "settingsstore.h"
#include "settingswindow.h"
#include "slideshow.h"
#include "stubhome.h"
#include "updates.h"
#include "viewbridge.h"

#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusVariant>
#include <QFile>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

const QString service = u"org.bigscreen.Ambient"_s;
const QString path = u"/org/bigscreen/Ambient"_s;

// A second connection to the private bus, so calls really travel over the bus.
QDBusConnection client()
{
    return QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"client"_s);
}

QVariant busProperty(const QString &name)
{
    QDBusMessage call = QDBusMessage::createMethodCall(
        service, path, u"org.freedesktop.DBus.Properties"_s, u"Get"_s);
    call << service << name;
    const QDBusMessage reply = client().call(call, QDBus::BlockWithGui);
    return reply.arguments().value(0).value<QDBusVariant>().variant();
}

QString startedBy()
{
    QDBusMessage call = QDBusMessage::createMethodCall(
        service, path, u"org.freedesktop.DBus.Properties"_s, u"Get"_s);
    call << service + u".Local"_s << u"StartedBy"_s;
    const QDBusMessage reply = client().call(call, QDBus::BlockWithGui);
    return reply.arguments().value(0).value<QDBusVariant>().variant().toString();
}

QJsonObject execute(const QString &request)
{
    QDBusMessage call = QDBusMessage::createMethodCall(service, path, service, u"Execute"_s);
    call << request;
    const QDBusMessage reply = client().call(call, QDBus::BlockWithGui);
    return QJsonDocument::fromJson(reply.arguments().value(0).toString().toUtf8()).object();
}

} // namespace

class PropertiesWatcher : public QObject {
    Q_OBJECT
public:
    QList<QVariantMap> changes;
    int stateSignals = 0;
public Q_SLOTS:
    void onProperties(const QString &, const QVariantMap &changed, const QStringList &)
    {
        changes.append(changed);
    }
    void onState() { ++stateSignals; }
};

class TestDBusEndpoint : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void ownsNameAndSecondInstanceExits()
    {
        QTemporaryDir temp;
        App first(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QCOMPARE(first.start(), kExitOk);
        QVERIFY(client().interface()->isServiceRegistered(service));
        QDBusConnection other
            = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"second"_s);
        App second(temp.path(), temp.filePath(u"cache"_s), other);
        QCOMPARE(second.start(), kExitAlreadyRunning);
        QDBusConnection::disconnectFromBus(u"second"_s);
    }

    void pathAlreadyTakenFails()
    {
        QTemporaryDir temp;
        QObject squatter;
        QVERIFY(QDBusConnection::sessionBus().registerObject(path, &squatter));
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QCOMPARE(app.start(), kExitAlreadyRunning);
        QDBusConnection::sessionBus().unregisterObject(path);
    }

    void propertiesProtocolVersionState()
    {
        QTemporaryDir temp;
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QCOMPARE(app.start(), kExitOk);
        QCOMPARE(busProperty(u"Protocol"_s).toUInt(), 1u);
        QCOMPARE(busProperty(u"Version"_s).toString(), QStringLiteral(AMBIENT_VERSION));
        QCOMPARE(busProperty(u"State"_s).toString(), u"idle"_s);
    }

    void propertiesChangedOnStateChange()
    {
        QTemporaryDir temp;
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QCOMPARE(app.start(), kExitOk);
        PropertiesWatcher watcher;
        QVERIFY(client().connect(service, path, u"org.freedesktop.DBus.Properties"_s,
            u"PropertiesChanged"_s, &watcher,
            SLOT(onProperties(QString, QVariantMap, QStringList))));
        QVERIFY(
            client().connect(service, path, service, u"StateChanged"_s, &watcher, SLOT(onState())));
        QVERIFY(execute(u"{\"id\":\"a\",\"command\":\"start\"}"_s).value(u"ok"_s).toBool());
        QTRY_COMPARE_WITH_TIMEOUT(watcher.changes.size(), 1, 5000);
        QCOMPARE(watcher.changes.first(), (QVariantMap { { u"State"_s, u"active"_s } }));
        QTRY_COMPARE_WITH_TIMEOUT(watcher.stateSignals, 1, 5000);
        QCOMPARE(busProperty(u"State"_s).toString(), u"active"_s);
        execute(u"{\"id\":\"b\",\"command\":\"stop\"}"_s);
        QTRY_COMPARE_WITH_TIMEOUT(watcher.changes.size(), 2, 5000);
    }

    void endsCleanlyWhileShowing()
    {
        QTemporaryDir temp;
        {
            App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
            QCOMPARE(app.start(), kExitOk);
            QVERIFY(execute(u"{\"id\":\"show\",\"command\":\"start\"}"_s).value(u"ok"_s).toBool());
            QTRY_VERIFY_WITH_TIMEOUT(app.window().exposed(), 5000);
            // On the way out the window reports that it is hidden; nothing it tells is gone yet.
        }
        QVERIFY(!QDBusConnection::sessionBus().interface()->isServiceRegistered(service));
    }

    // The session that ends because the service stops is not the moment to install a release.
    void shutdownGivesTheSoundBackAndStartsNoUpdate()
    {
        QTemporaryDir temp;
        fake::FakeSystemd systemd;
        QVERIFY(systemd.publish());
        fake::FakeBridge bridge;
        QVERIFY(bridge.publish());
        const QString data = temp.filePath(u"data"_s);
        fake::writeFile(data + u"/update-state.json"_s,
            updateRecordToJson({ u"2026-12-06T04:51:00Z"_s, u"staged"_s, u"v999.0.0"_s,
                QString::fromLatin1(kWaitReason) }));
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus(),
            QDBusConnection(QString()), data);
        QCOMPARE(app.start(), kExitOk);
        QCOMPARE(app.updates().waiting(), u"v999.0.0"_s);
        QVERIFY(execute(u"{\"id\":\"q1\",\"command\":\"start\"}"_s).value(u"ok"_s).toBool());
        QTRY_VERIFY_WITH_TIMEOUT(app.window().exposed(), 5000);
        bool done = false;
        app.shutdown([&] { done = true; });
        QTRY_VERIFY(done);
        QCOMPARE(bridge.named(u"End"_s), QStringList { u"End i1"_s });
        QTest::qWait(200);
        QCOMPARE(systemd.started(), QStringList { });
    }

    // The updater waits for a requested session also while the bridge is asked; when that is
    // stopped before it showed, the release is installed then, not after the next session.
    void requestStoppedDuringTheTakeLetsTheUpdateStart()
    {
        QTemporaryDir temp;
        fake::FakeSystemd systemd;
        QVERIFY(systemd.publish());
        fake::FakeBridge bridge;
        bridge.holdBegin = true;
        QVERIFY(bridge.publish());
        const QString data = temp.filePath(u"data"_s);
        fake::writeFile(data + u"/update-state.json"_s,
            updateRecordToJson({ u"2026-12-06T04:51:00Z"_s, u"staged"_s, u"v999.0.0"_s,
                QString::fromLatin1(kWaitReason) }));
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus(),
            QDBusConnection(QString()), data);
        QCOMPARE(app.start(), kExitOk);
        QVERIFY(execute(u"{\"id\":\"u1\",\"command\":\"start\"}"_s).value(u"ok"_s).toBool());
        QTRY_COMPARE(bridge.held(), 1);
        QCOMPARE(startedBy(), u"request"_s);
        QTest::qWait(100);
        QCOMPARE(systemd.started(), QStringList { });
        QVERIFY(execute(u"{\"id\":\"u2\",\"command\":\"stop\"}"_s).value(u"ok"_s).toBool());
        QTRY_COMPARE(
            systemd.started(), QStringList { u"StartUnit plasma-ambient-update.service"_s });
        QVERIFY(!app.window().window());
    }

    void executeOverTheBus()
    {
        QTemporaryDir temp;
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QCOMPARE(app.start(), kExitOk);
        const QJsonObject reply = execute(u"{\"id\":\"s1\",\"command\":\"get_state\"}"_s);
        QCOMPARE(reply.value(u"id"_s).toString(), u"s1"_s);
        QCOMPARE(
            reply.value(u"result"_s).toObject().value(u"component"_s).toString(), u"ambient"_s);
        QCOMPARE(app.controller().state(), u"idle"_s);
    }

    void immichSecretsReachTheClient()
    {
        QTemporaryDir temp;
        fake::FakeImmich server;
        SettingsStore store(temp.path());
        QVERIFY(store.saveSecrets({ server.base().toString() + u"/api/"_s, server.key }));
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QVERIFY(app.immich().configured());
        const auto immich
            = [&app] { return app.controller().getState().value(u"immich"_s).toObject(); };
        QCOMPARE(immich().value(u"configured"_s), true);
        QCOMPARE(immich().value(u"connected"_s), false);
        bool listed = false;
        app.immich().albums([&](ImmichResult, const QList<NamedId> &) { listed = true; });
        QTRY_VERIFY(listed);
        QCOMPARE(immich().value(u"connected"_s), true);
        // The address went through the same normalisation as on entry.
        QCOMPARE(server.server.requests.last().path(), QByteArray("/api/albums"));

        QTest::ignoreMessage(QtWarningMsg,
            QRegularExpression(u"the stored Immich address is not usable: the address must"_s));
        app.applySecrets({ u"ftp://example.org"_s, u"k"_s });
        QVERIFY(!app.immich().configured());
        QCOMPARE(immich().value(u"configured"_s), false);
        QCOMPARE(immich().value(u"connected"_s), false);
        app.applySecrets({ });
        QVERIFY(!app.immich().configured());
    }

    void videoUnavailableReachesTheSlideshow()
    {
        QTemporaryDir temp;
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QVERIFY(app.slideshow().videoSupported());
        QTest::ignoreMessage(QtWarningMsg, "Qt Multimedia is not available; videos are skipped");
        app.bridge().reportVideoUnavailable();
        app.bridge().reportVideoUnavailable(); // said once
        QVERIFY(!app.slideshow().videoSupported());
    }

    void openSettingsShowsTheWindowAndTheLockClosesIt()
    {
        QTemporaryDir temp;
        fake::FakeScreenSaver saver;
        QVERIFY(saver.publish());
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QCOMPARE(app.start(), kExitOk);
        QVERIFY(execute(u"{\"id\":\"s1\",\"command\":\"start\"}"_s).value(u"ok"_s).toBool());
        QCOMPARE(app.controller().state(), u"active"_s);
        app.endpoint().openSettingsRequested();
        QVERIFY(app.settingsWindow().window());
        // Asking for the settings ends the session.
        QTRY_COMPARE(app.controller().state(), u"idle"_s);
        saver.setActive(true);
        QTRY_VERIFY(!app.settingsWindow().window());
        app.endpoint().openSettingsRequested();
        QVERIFY(!app.settingsWindow().window());
        saver.setActive(false);
        QTRY_VERIFY(!app.controller().inputs().locked);
    }

    // The suite's contract (section 10): OpenSettings fails with Error.Locked while locked.
    void openSettingsWhileLockedIsAnError()
    {
        QTemporaryDir temp;
        fake::FakeScreenSaver saver;
        saver.active = true;
        QVERIFY(saver.publish());
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QCOMPARE(app.start(), kExitOk);
        QTRY_VERIFY(app.controller().inputs().locked);
        QSignalSpy open(&app.endpoint(), &DBusEndpoint::openSettingsRequested);
        const QDBusMessage reply
            = client().call(QDBusMessage::createMethodCall(
                                service, path, u"org.bigscreen.Ambient.Local"_s, u"OpenSettings"_s),
                QDBus::BlockWithGui);
        QCOMPARE(reply.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(reply.errorName(), u"org.bigscreen.Ambient.Error.Locked"_s);
        QCOMPARE(open.size(), 0);
        QVERIFY(!app.settingsWindow().window());
    }

    void settingsWindowSeesTheBridgeAndTheCache()
    {
        QTemporaryDir temp;
        QDBusConnection other
            = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"bridge"_s);
        QVERIFY(other.registerService(u"org.bigscreen.Bridge"_s));
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QCOMPARE(app.start(), kExitOk);
        app.endpoint().openSettingsRequested();
        SettingsController *model = app.settingsWindow().model();
        QVERIFY(model);
        const auto cell = [model](int index) {
            return model->status().at(index).toMap().value(u"value"_s).toString();
        };
        QCOMPARE(cell(2), u"Running"_s);
        QVERIFY(other.unregisterService(u"org.bigscreen.Bridge"_s));
        QTRY_COMPARE(cell(2), u"Not running"_s);
        QDBusConnection::disconnectFromBus(u"bridge"_s);
        QCOMPARE(cell(4), u"0 MB of 1 GB"_s);
        // Clearing goes to the slideshow's cache.
        QVERIFY(app.cache().prepare());
        QFile file(app.cache().filePath(u"commons-1"_s));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(2 << 20, 'x'));
        file.close();
        app.cache().add(u"commons-1"_s, { });
        QCOMPARE(cell(4), u"2 MB of 1 GB"_s);
        // OK, then Down from Cancel to the button, and OK.
        model->locate(u"clear_cache"_s);
        model->key(Qt::Key_Return);
        model->key(Qt::Key_Down);
        model->key(Qt::Key_Return);
        QCOMPARE(app.cache().totalBytes(), 0);
        // A new Immich server goes to the client.
        model->locate(u"immich_server"_s);
        model->key(Qt::Key_Return);
        QVERIFY(model->submitText(u"https://immich.example"_s));
        model->locate(u"immich_key"_s);
        model->key(Qt::Key_Return);
        QVERIFY(model->submitText(u"k"_s));
        QVERIFY(app.immich().configured());
    }

    void startedBySaysWhetherTheUpdaterMaySwitch()
    {
        QTemporaryDir temp;
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus(),
            QDBusConnection(QString()), temp.filePath(u"data"_s));
        QCOMPARE(app.start(), kExitOk);
        QCOMPARE(startedBy(), u"none"_s);
        app.controller().updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
        QCOMPARE(app.controller().session(), Session::Idle);
        QCOMPARE(startedBy(), u"idle"_s);
        app.controller().updateInputs([](PolicyInputs &inputs) { inputs.idle = false; });
        QVERIFY(execute(u"{\"id\":\"s9\",\"command\":\"start\"}"_s).value(u"ok"_s).toBool());
        QCOMPARE(startedBy(), u"request"_s);
    }

    void openSettingsIsOnTheLocalInterfaceOnly()
    {
        QTemporaryDir temp;
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QCOMPARE(app.start(), kExitOk);
        QSignalSpy open(&app.endpoint(), &DBusEndpoint::openSettingsRequested);
        // Qt warns three times about a call to a member the interface does not have.
        for (int i = 0; i < 3; ++i)
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"no slot|find slot"_s));
        const QDBusMessage wrong = client().call(
            QDBusMessage::createMethodCall(service, path, service, u"OpenSettings"_s),
            QDBus::BlockWithGui);
        QCOMPARE(wrong.type(), QDBusMessage::ErrorMessage);
        const QDBusMessage right
            = client().call(QDBusMessage::createMethodCall(
                                service, path, u"org.bigscreen.Ambient.Local"_s, u"OpenSettings"_s),
                QDBus::BlockWithGui);
        QCOMPARE(right.type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE_WITH_TIMEOUT(open.size(), 1, 5000);
    }
};

QTEST_MAIN(TestDBusEndpoint)
#include "test_dbusendpoint.moc"
