#include "ambientwindow.h"
#include "bridgeclient.h"
#include "controller.h"
#include "displayclient.h"
#include "fakebridge.h"
#include "fakeclock.h"
#include "fakedisplay.h"
#include "settingsstore.h"
#include "testrandom.h"
#include "viewbridge.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

QJsonObject call(Controller &controller, const QJsonObject &request)
{
    return QJsonDocument::fromJson(
        controller.execute(QJsonDocument(request).toJson(QJsonDocument::Compact)))
        .object();
}

int counter = 0;

MediaItem scenicItem()
{
    MediaItem item;
    item.key = u"commons-1"_s;
    return item;
}

QJsonObject command(Controller &controller, const QString &name, QJsonObject arguments = { })
{
    arguments.insert(u"id"_s, u"r%1"_s.arg(++counter));
    arguments.insert(u"command"_s, name);
    return call(controller, arguments);
}

QString errorOf(const QJsonObject &reply)
{
    return reply.value(u"error"_s).toObject().value(u"code"_s).toString();
}

struct Fixture {
    QTemporaryDir temp;
    SettingsStore store { temp.filePath(u"config"_s) };
    Controller controller { store, u"1.2.3"_s };
};

const QString kTake = uR"(Begin ambient ambient_manual {"release_audio":true,"resume":true})"_s;

// The controller with its window and a client of the fake bridge.
struct BridgeFixture : Fixture {
    explicit BridgeFixture(int takeTimeoutMs = 4500)
        : client(QDBusConnection::sessionBus(), 1500, takeTimeoutMs)
    {
        controller.useBridge(client);
    }
    fake::FakeClock clock;
    ViewBridge view { clock, ambient::test::fixed(0.5) };
    AmbientWindow window { controller, view };
    fake::FakeBridge bridge;
    bool published = bridge.publish();
    BridgeClient client;

    // The client is done with its question at start-up: it ended what the answer named, so the
    // answer has reached it.
    bool ready()
    {
        bridge.active = { { { u"id"_s, u"old"_s }, { u"owner"_s, u"ambient"_s } } };
        const QStringList asked { u"List"_s, u"End old"_s };
        const bool done
            = published && QTest::qWaitFor([&] { return bridge.calls == asked; }, 10000);
        bridge.calls.clear();
        return done;
    }
    bool ok(const QString &name) { return command(controller, name).value(u"ok"_s).toBool(); }
    bool mapped() const { return window.window() != nullptr; }
    QJsonValue sound() const { return controller.getState().value(u"sound"_s); }
    void idle(bool value)
    {
        controller.updateInputs([value](PolicyInputs &inputs) { inputs.idle = value; });
    }
};

} // namespace

class TestController : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void startMakesActiveAndEmitsOnce()
    {
        Fixture f;
        QSignalSpy changed(&f.controller, &Controller::stateChanged);
        QSignalSpy property(&f.controller, &Controller::statePropertyChanged);
        QSignalSpy session(&f.controller, &Controller::sessionChanged);
        QCOMPARE(f.controller.state(), u"idle"_s);
        QVERIFY(command(f.controller, u"start"_s, { { u"reason"_s, u"remote"_s } })
                .value(u"ok"_s)
                .toBool());
        QCOMPARE(f.controller.state(), u"active"_s);
        QCOMPARE(f.controller.session(), Session::Manual);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(property.size(), 1);
        QCOMPARE(property.first().first().toString(), u"active"_s);
        QCOMPARE(session.size(), 1);
        QVERIFY(command(f.controller, u"start"_s).value(u"ok"_s).toBool());
        QCOMPARE(changed.size(), 1);
    }

    void stopReturnsToIdle()
    {
        Fixture f;
        command(f.controller, u"start"_s);
        f.controller.setCurrent(scenicItem());
        QVERIFY(!f.controller.getState().value(u"current"_s).isNull());
        QSignalSpy property(&f.controller, &Controller::statePropertyChanged);
        QCOMPARE(command(f.controller, u"stop"_s).value(u"result"_s).toObject(), QJsonObject { });
        QCOMPARE(f.controller.state(), u"idle"_s);
        QVERIFY(f.controller.getState().value(u"current"_s).isNull());
        QCOMPARE(property.size(), 1);
        QVERIFY(command(f.controller, u"stop"_s).value(u"ok"_s).toBool());
        QCOMPARE(property.size(), 1);
    }

    void nextWhileIdleIsNotReady()
    {
        Fixture f;
        QSignalSpy next(&f.controller, &Controller::nextRequested);
        QCOMPARE(errorOf(command(f.controller, u"next"_s)), u"not_ready"_s);
        command(f.controller, u"start"_s);
        QVERIFY(command(f.controller, u"next"_s).value(u"ok"_s).toBool());
        QCOMPARE(next.size(), 1);
    }

    void startWhileLockedIsLocked()
    {
        Fixture f;
        command(f.controller, u"start"_s);
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.locked = true; });
        QCOMPARE(f.controller.state(), u"idle"_s);
        QCOMPARE(errorOf(command(f.controller, u"start"_s)), u"locked"_s);
        QCOMPARE(f.controller.state(), u"idle"_s);
        QVERIFY(f.controller.inputs().locked);
    }

    void inputEndsTheSessionAndNeedsAFreshIdle()
    {
        Fixture f;
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
        QCOMPARE(f.controller.session(), Session::Idle);
        f.controller.endByInput();
        QCOMPARE(f.controller.session(), Session::None);
        QVERIFY(!f.controller.inputs().idle);
    }

    void blockedStartIsLoggedOncePerReason()
    {
        Fixture f;
        static QStringList logged;
        logged.clear();
        const auto previous
            = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &,
                                         const QString &message) { logged.append(message); });
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.enabled = false; });
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.enabled = true; });
        f.controller.endByInput();
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.inhibited = true; });
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
        qInstallMessageHandler(previous);
        QCOMPARE(
            logged, (QStringList { u"not starting: disabled"_s, u"not starting: inhibited"_s }));
        QCOMPARE(f.controller.session(), Session::None);
    }

    void repeatedIdReturnsFirstReplyAndDoesNothing()
    {
        Fixture f;
        const QJsonObject start { { u"id"_s, u"same"_s }, { u"command"_s, u"start"_s } };
        const QJsonObject first = call(f.controller, start);
        command(f.controller, u"stop"_s);
        QCOMPARE(call(f.controller, start), first);
        QCOMPARE(f.controller.state(), u"idle"_s);
        const QJsonObject bad { { u"id"_s, u"bad"_s }, { u"command"_s, u"dance"_s } };
        QCOMPARE(call(f.controller, bad), call(f.controller, bad));
    }

    void unknownCommandUnsupported()
    {
        Fixture f;
        QCOMPARE(errorOf(command(f.controller, u"dance"_s)), u"unsupported"_s);
    }

    void unknownArgumentInvalid()
    {
        Fixture f;
        QCOMPARE(errorOf(command(f.controller, u"stop"_s, { { u"now"_s, true } })),
            u"invalid_request"_s);
        QCOMPARE(errorOf(command(f.controller, u"configure"_s, { { u"motion"_s, u"fast"_s } })),
            u"invalid_request"_s);
    }

    void oversizedRequestInvalid()
    {
        Fixture f;
        const QJsonObject reply = call(f.controller,
            { { u"id"_s, u"big"_s }, { u"command"_s, u"get_state"_s },
                { u"pad"_s, QString(17000, u'x') } });
        QCOMPARE(errorOf(reply), u"invalid_request"_s);
        QCOMPARE(reply.value(u"id"_s).toString(), QString());
    }

    void replyWithoutIdHasEmptyId()
    {
        Fixture f;
        const QJsonObject reply = QJsonDocument::fromJson(f.controller.execute("[1]")).object();
        QCOMPARE(reply.value(u"id"_s).toString(), QString());
        QCOMPARE(errorOf(reply), u"invalid_request"_s);
    }

    void configurePersistsAndReturnsContractKeys()
    {
        Fixture f;
        QSignalSpy settings(&f.controller, &Controller::settingsChanged);
        QSignalSpy changed(&f.controller, &Controller::stateChanged);
        const QJsonObject reply = command(
            f.controller, u"configure"_s, { { u"interval"_s, 90 }, { u"motion"_s, u"reduced"_s } });
        QVERIFY(reply.value(u"ok"_s).toBool());
        const QJsonObject result = reply.value(u"result"_s).toObject();
        QCOMPARE(result, f.controller.settings().configurable());
        QCOMPARE(result.value(u"interval"_s).toInt(), 90);
        QCOMPARE(result.value(u"motion"_s).toString(), u"reduced"_s);
        QVERIFY(!result.contains(u"music_players"_s));
        QCOMPARE(settings.size(), 1);
        QCOMPARE(changed.size(), 1);
        SettingsStore again(f.store.directory());
        QCOMPARE(again.load({ u"all"_s }).interval(), 90);

        // The same values again change nothing.
        QVERIFY(command(f.controller, u"configure"_s, { { u"interval"_s, 90 } })
                .value(u"ok"_s)
                .toBool());
        QCOMPARE(settings.size(), 1);
        QCOMPARE(changed.size(), 1);
    }

    void configureDisabledEndsAnIdleSession()
    {
        Fixture f;
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
        QCOMPARE(f.controller.session(), Session::Idle);
        command(f.controller, u"configure"_s, { { u"enabled"_s, false } });
        QCOMPARE(f.controller.session(), Session::None);
        QVERIFY(!f.controller.inputs().enabled);
    }

    void configureUnknownCollectionNotFound()
    {
        Fixture f;
        QCOMPARE(
            errorOf(command(f.controller, u"configure"_s, { { u"collection"_s, u"deserts"_s } })),
            u"not_found"_s);
        QVERIFY(command(f.controller, u"configure"_s, { { u"collection"_s, u"space"_s } })
                .value(u"ok"_s)
                .toBool());
    }

    void configureImmichNeedsTheServer()
    {
        Fixture f;
        QCOMPARE(errorOf(command(f.controller, u"configure"_s, { { u"source"_s, u"immich"_s } })),
            u"not_ready"_s);
        f.controller.setImmichStatus(true, false);
        QVERIFY(command(f.controller, u"configure"_s, { { u"source"_s, u"immich"_s } })
                .value(u"ok"_s)
                .toBool());
        const QJsonObject immich = f.controller.getState().value(u"immich"_s).toObject();
        QCOMPARE(immich.value(u"configured"_s).toBool(), true);
        QCOMPARE(immich.value(u"connected"_s).toBool(), false);
    }

    void configureThatCannotSaveIsInternal()
    {
        QTemporaryDir temp;
        QVERIFY(QFile(temp.filePath(u"file"_s)).open(QIODevice::WriteOnly));
        SettingsStore store(temp.filePath(u"file/config"_s));
        Controller controller(store, u"1.2.3"_s);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"cannot create"_s));
        QCOMPARE(
            errorOf(command(controller, u"configure"_s, { { u"interval"_s, 90 } })), u"internal"_s);
        QCOMPARE(controller.settings().interval(), Settings().interval());
    }

    void corruptSettingsAreReported()
    {
        QTemporaryDir temp;
        QFile file(temp.filePath(u"settings.json"_s));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("nope");
        file.close();
        SettingsStore store(temp.path());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"not a JSON object"_s));
        Controller controller(store, u"1.2.3"_s);
        QCOMPARE(controller.settings(), Settings());
    }

    void getStateNeverFails()
    {
        Fixture f;
        const QJsonObject reply = command(f.controller, u"get_state"_s);
        QVERIFY(reply.value(u"ok"_s).toBool());
        const QJsonObject state = reply.value(u"result"_s).toObject();
        QCOMPARE(state.value(u"version"_s).toString(), u"1.2.3"_s);
        QCOMPARE(f.controller.version(), u"1.2.3"_s);
        QCOMPARE(state.value(u"ready"_s).toBool(), true);
        QCOMPARE(state.value(u"capabilities"_s).toArray().size(), 5);
        QCOMPARE(state.value(u"collections"_s).toArray().size(), scenicCollections().size());
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.locked = true; });
        QVERIFY(command(f.controller, u"get_state"_s).value(u"ok"_s).toBool());
    }

    void stateChangedOnlyOnRealChange()
    {
        Fixture f;
        QSignalSpy changed(&f.controller, &Controller::stateChanged);
        command(f.controller, u"get_state"_s);
        f.controller.setImmichStatus(false, false);
        f.controller.setCurrent(std::nullopt);
        QCOMPARE(changed.size(), 0);
        f.controller.setImmichStatus(true, true);
        QCOMPARE(changed.size(), 1);
        f.controller.setCurrent(scenicItem());
        QCOMPARE(changed.size(), 2);
    }

    // A person's start asks for the sound first; nothing is mapped before the bridge answered.
    void manualStartTakesBeforeMapping()
    {
        BridgeFixture f;
        QVERIFY(f.ready());
        QCOMPARE(f.controller.getState().value(u"features"_s).toArray(),
            QJsonArray { u"sound_takeover"_s });
        f.bridge.holdBegin = true;
        QSignalSpy sessions(&f.controller, &Controller::sessionChanged);
        QVERIFY(f.ok(u"start"_s));
        QCOMPARE(f.controller.state(), u"active"_s);
        QTRY_COMPARE(f.bridge.held(), 1);
        // Asked for again meanwhile: the same session. Nothing shows yet for `next` to change.
        QVERIFY(f.ok(u"start"_s));
        QVERIFY(f.ok(u"next"_s));
        QTest::qWait(200);
        QCOMPARE(f.bridge.calls, QStringList { kTake });
        QVERIFY(!f.mapped());
        QCOMPARE(sessions.size(), 0);
        QVERIFY(f.sound().isNull());
        QCOMPARE(f.controller.shown(), Session::None);

        QSignalSpy changed(&f.controller, &Controller::stateChanged);
        f.bridge.release();
        QTRY_VERIFY(f.mapped());
        QCOMPARE(sessions.size(), 1);
        QCOMPARE(f.controller.shown(), Session::Manual);
        QCOMPARE(f.sound().toString(), u"free"_s);
        QCOMPARE(changed.size(), 1);
        // Asked for again while it shows: nothing new.
        QVERIFY(f.ok(u"start"_s));
        QTest::qWait(100);
        QCOMPARE(f.bridge.calls, QStringList { kTake });
    }

    // The bridge is asked once the film has given the display back: it finds the film paused.
    void theDisplayComesBeforeTheSound()
    {
        BridgeFixture f;
        fake::FakeDisplay display;
        display.inUse = true;
        display.holdYield = true;
        QVERIFY(display.publish());
        DisplayClient client(QDBusConnection::sessionBus());
        f.controller.useDisplay(client);
        QVERIFY(f.ready());
        QTRY_VERIFY(client.taken());
        QVERIFY(f.ok(u"start"_s));
        QTRY_COMPARE(display.held(), 1);
        QTest::qWait(100);
        QCOMPARE(f.bridge.calls, QStringList { });
        QVERIFY(!f.mapped());
        display.giveBack();
        QTRY_VERIFY(f.mapped());
        QCOMPARE(f.bridge.calls, QStringList { kTake });
        QVERIFY(f.ok(u"stop"_s));
        QTRY_COMPARE(f.bridge.named(u"End"_s), QStringList { u"End i1"_s });
        QTRY_COMPARE(display.calls.size(), 2);
    }

    void idleStartCallsNothing()
    {
        BridgeFixture f;
        QVERIFY(f.ready());
        f.idle(true);
        QCOMPARE(f.controller.session(), Session::Idle);
        QVERIFY(f.mapped());
        QVERIFY(f.sound().isNull());
        QTest::qWait(200);
        f.idle(false);
        QVERIFY(!f.mapped());
        f.idle(true);
        f.controller.endByInput();
        QTest::qWait(200);
        QCOMPARE(f.bridge.calls, QStringList { });
    }

    void stopEndsOnceAfterUnmap()
    {
        BridgeFixture f;
        QVERIFY(f.ready());
        f.bridge.released = { false };
        QVERIFY(f.ok(u"start"_s));
        QTRY_VERIFY(f.mapped());
        QCOMPARE(f.sound().toString(), u"busy"_s);
        // The last to hear of the end: the window is gone, and an End sent before that would
        // arrive while this waits.
        QStringList atUnmap { u"not told"_s };
        connect(&f.controller, &Controller::sessionChanged, &f.window, [&] {
            QVERIFY(!f.mapped());
            QTest::qWait(200);
            atUnmap = f.bridge.named(u"End"_s);
        });
        QVERIFY(f.ok(u"stop"_s));
        QCOMPARE(atUnmap, QStringList { });
        QVERIFY(f.sound().isNull());
        QTRY_COMPARE(f.bridge.named(u"End"_s), QStringList { u"End i1"_s });
        QVERIFY(f.ok(u"stop"_s));
        QTest::qWait(200);
        QCOMPARE(f.bridge.calls, (QStringList { kTake, u"End i1"_s }));
    }

    // The rules of an idle start stay as they are: the bridge has no part in them.
    void idleStillBlockedWhileVideoPlays()
    {
        BridgeFixture f;
        QVERIFY(f.ready());
        const auto set = [&f](const std::function<void(PolicyInputs &)> &change) {
            f.controller.updateInputs(change);
            return f.controller.session();
        };
        const auto video = [](Playback status, qint64 pausedFor) {
            return QList<PlayerSnapshot> { { u"org.mpris.MediaPlayer2.vlc"_s, PlayerKind::Video,
                status, pausedFor } };
        };
        QCOMPARE(set([&](PolicyInputs &inputs) {
            inputs.idle = true;
            inputs.players = video(Playback::Playing, 0);
        }),
            Session::None);
        QCOMPARE(set([&](PolicyInputs &inputs) { inputs.players = video(Playback::Paused, 299); }),
            Session::None);
        QCOMPARE(set([&](PolicyInputs &inputs) {
            inputs.players = video(Playback::Paused, 300);
            inputs.inhibited = true;
        }),
            Session::None);
        QCOMPARE(set([](PolicyInputs &inputs) {
            inputs.inhibited = false;
            inputs.glanceState = u"fullscreen"_s;
        }),
            Session::None);
        QCOMPARE(set([](PolicyInputs &inputs) {
            inputs.glanceState = u"idle"_s;
            inputs.assistState = u"listening"_s;
        }),
            Session::None);
        QVERIFY(!f.mapped());
        QCOMPARE(set([](PolicyInputs &inputs) { inputs.assistState = u"idle"_s; }), Session::Idle);
        QVERIFY(f.mapped());
        // A video that starts ends it.
        QCOMPARE(set([&](PolicyInputs &inputs) { inputs.players = video(Playback::Playing, 0); }),
            Session::None);
        QTest::qWait(200);
        QCOMPARE(f.bridge.calls, QStringList { });
    }

    void fallbacksMatchTheContract_data()
    {
        QTest::addColumn<QString>("bridge");
        QTest::addColumn<QStringList>("asked"); // while the session shows
        QTest::addColumn<QStringList>("after"); // when it ends
        QTest::addColumn<QString>("sound"); // empty: nothing is held
        const QStringList end { u"End i1"_s };
        QTest::newRow("0.14 knows no resume")
            << u"noResume"_s
            << QStringList { kTake, uR"(Begin ambient ambient_manual {"release_audio":true})"_s }
            << end << u"free"_s;
        QTest::newRow("0.13 knows no options")
            << u"noOptions"_s << QStringList { kTake, u"Begin ambient ambient_manual"_s } << end
            << u"unknown"_s;
        // It does not say whether something was started: looked up, but not while Ambient shows.
        QTest::newRow("failed") << u"org.freedesktop.DBus.Error.Failed"_s << QStringList { kTake }
                                << QStringList { u"List"_s } << QString();
        QTest::newRow("busy") << u"org.bigscreen.Bridge.Error.Busy"_s << QStringList { kTake }
                              << QStringList { } << QString();
        QTest::newRow("absent") << u"absent"_s << QStringList { } << QStringList { } << QString();
    }
    void fallbacksMatchTheContract()
    {
        QFETCH(QString, bridge);
        QFETCH(QStringList, asked);
        QFETCH(QStringList, after);
        QFETCH(QString, sound);
        BridgeFixture f;
        QVERIFY(f.ready());
        f.bridge.noResume = bridge == u"noResume"_s;
        f.bridge.noOptions = bridge == u"noOptions"_s;
        if (bridge.startsWith(u"org."_s))
            f.bridge.beginError = bridge;
        if (bridge == u"absent"_s)
            f.bridge.unpublish();
        QVERIFY(f.ok(u"start"_s));
        QTRY_VERIFY(f.mapped());
        QTest::qWait(200);
        QCOMPARE(f.bridge.calls, asked);
        QCOMPARE(f.sound(), sound.isEmpty() ? QJsonValue() : QJsonValue(sound));
        QVERIFY(f.ok(u"stop"_s));
        QTest::qWait(200);
        QCOMPARE(f.bridge.calls, asked + after);
    }

    // No answer in time: the session shows without a hold. List would name an interruption whose
    // end lets the film go on under Ambient, so the bridge is not asked while it shows; an answer
    // that still comes is the hold.
    void lateAnswerIsAdoptedWhileTheSessionShows()
    {
        BridgeFixture f(300);
        QVERIFY(f.ready());
        f.bridge.holdBegin = true;
        QVERIFY(f.ok(u"start"_s));
        QTRY_VERIFY(f.mapped());
        QVERIFY(f.sound().isNull());
        QTest::qWait(300);
        QCOMPARE(f.bridge.calls, QStringList { kTake });
        f.bridge.release();
        QTRY_COMPARE(f.sound().toString(), u"free"_s);
        QVERIFY(f.mapped());
        QTest::qWait(200);
        QCOMPARE(f.bridge.calls, QStringList { kTake });
        QVERIFY(f.ok(u"stop"_s));
        QTest::qWait(300);
        QCOMPARE(f.bridge.calls, (QStringList { kTake, u"End i1"_s }));
    }

    // The session ends and the answer never came: List at once, not when the call gives up. An
    // answer after all that brings no second End.
    void unansweredTakeIsLookedUpWhenTheSessionEnds()
    {
        BridgeFixture f(300);
        QVERIFY(f.ready());
        f.bridge.holdBegin = true;
        QVERIFY(f.ok(u"start"_s));
        QTRY_VERIFY(f.mapped());
        QTest::qWait(300);
        QCOMPARE(f.bridge.calls, QStringList { kTake });
        QVERIFY(f.ok(u"stop"_s));
        QVERIFY(!f.mapped());
        QVERIFY(f.sound().isNull());
        QTRY_COMPARE_WITH_TIMEOUT(
            f.bridge.calls, (QStringList { kTake, u"List"_s, u"End i1"_s }), 5000);
        QCOMPARE(f.bridge.held(), 1);
        f.bridge.release();
        QTest::qWait(300);
        QCOMPARE(f.bridge.calls.size(), 3);
    }

    // Stopped before the time is up: looked up when it is.
    void stoppedTakeThatIsNeverAnsweredIsLookedUp()
    {
        BridgeFixture f(300);
        QVERIFY(f.ready());
        f.bridge.holdBegin = true;
        QVERIFY(f.ok(u"start"_s));
        QTRY_COMPARE(f.bridge.held(), 1);
        QVERIFY(f.ok(u"stop"_s));
        QTRY_COMPARE_WITH_TIMEOUT(
            f.bridge.calls, (QStringList { kTake, u"List"_s, u"End i1"_s }), 5000);
        QVERIFY(!f.mapped());
    }

    // The next session asks before List was sent for the last one: List waits until that one is
    // over too, or it would end what its late answer brings.
    void listWaitsForTheTakeOfTheNextSession()
    {
        BridgeFixture f(300);
        QVERIFY(f.ready());
        f.bridge.holdBegin = true;
        QVERIFY(f.ok(u"start"_s));
        QVERIFY(f.ok(u"stop"_s));
        QVERIFY(f.ok(u"start"_s));
        QTRY_VERIFY(f.mapped());
        QTest::qWait(300);
        QCOMPARE(f.bridge.calls, (QStringList { kTake, kTake }));
        QVERIFY(f.ok(u"stop"_s));
        QTRY_COMPARE_WITH_TIMEOUT(f.bridge.calls,
            (QStringList { kTake, kTake, u"List"_s, u"End i1"_s, u"End i2"_s }), 5000);
    }

    // List failed. Ending what it would have named lets the film go on, so it is tried again when
    // the next session ends, not while one starts or shows.
    void failedListIsTriedAgainWhenASessionEnds_data()
    {
        QTest::addColumn<QString>("next");
        QTest::addColumn<QStringList>("asked");
        QTest::addColumn<QStringList>("after");
        const QStringList lookUp { u"List"_s, u"End lost"_s };
        QTest::newRow("granted") << u"granted"_s << QStringList { kTake }
                                 << QStringList { u"End i1"_s } + lookUp;
        QTest::newRow("busy") << u"org.bigscreen.Bridge.Error.Busy"_s << QStringList { kTake }
                              << lookUp;
        QTest::newRow("idle") << u"idle"_s << QStringList { } << lookUp;
    }
    void failedListIsTriedAgainWhenASessionEnds()
    {
        QFETCH(QString, next);
        QFETCH(QStringList, asked);
        QFETCH(QStringList, after);
        BridgeFixture f;
        QVERIFY(f.ready());
        f.bridge.active = { { { u"id"_s, u"lost"_s }, { u"owner"_s, u"ambient"_s } } };
        f.bridge.refuseList = true;
        f.bridge.beginError = u"org.freedesktop.DBus.Error.Failed"_s;
        QVERIFY(f.ok(u"start"_s));
        QTRY_VERIFY(f.mapped());
        QVERIFY(f.ok(u"stop"_s));
        QTRY_COMPARE(f.bridge.calls, (QStringList { kTake, u"List"_s }));
        QTest::qWait(200);
        f.bridge.calls.clear();

        f.bridge.refuseList = false;
        f.bridge.beginError = next.startsWith(u"org."_s) ? next : QString();
        if (next == u"idle"_s)
            f.idle(true);
        else
            QVERIFY(f.ok(u"start"_s));
        QTRY_VERIFY(f.mapped());
        QTest::qWait(300);
        QCOMPARE(f.bridge.calls, asked);
        f.controller.endByInput();
        QTRY_COMPARE(f.bridge.calls, asked + after);
    }

    // An idle session starts before List has answered: what it names is ended after that session.
    void listAnsweredWhileAnIdleSessionShowsEndsNothing()
    {
        BridgeFixture f;
        QVERIFY(f.ready());
        f.bridge.active = { { { u"id"_s, u"lost"_s }, { u"owner"_s, u"ambient"_s } } };
        f.bridge.beginError = u"org.freedesktop.DBus.Error.Failed"_s;
        QVERIFY(f.ok(u"start"_s));
        QTRY_VERIFY(f.mapped());
        QVERIFY(f.ok(u"stop"_s));
        f.idle(true);
        QVERIFY(f.mapped());
        QTest::qWait(300);
        QCOMPARE(f.bridge.calls, (QStringList { kTake, u"List"_s }));
        f.idle(false);
        QTRY_COMPARE(f.bridge.calls, (QStringList { kTake, u"List"_s, u"List"_s, u"End lost"_s }));
    }

    // The bridge goes away while it is asked, before or after the time is up: the session shows
    // and nothing is held.
    void bridgeThatLeavesDuringTheTake_data()
    {
        QTest::addColumn<int>("timeoutMs");
        QTest::newRow("waiting") << 60000;
        QTest::newRow("overdue") << 300;
    }
    void bridgeThatLeavesDuringTheTake()
    {
        QFETCH(int, timeoutMs);
        BridgeFixture f(timeoutMs);
        QVERIFY(f.ready());
        f.bridge.holdBegin = true;
        QVERIFY(f.ok(u"start"_s));
        QTRY_COMPARE(f.bridge.held(), 1);
        if (timeoutMs < 1000)
            QTRY_VERIFY(f.mapped());
        f.bridge.unpublish();
        QTRY_VERIFY(f.mapped());
        QVERIFY(f.sound().isNull());
        QVERIFY(f.bridge.publish());
        QTest::qWait(200);
        QVERIFY(f.ok(u"stop"_s));
        QTest::qWait(200);
        QCOMPARE(f.bridge.calls, QStringList { kTake });
    }

    // An older bridge refuses the first question after the stop: it is not asked the second one.
    void stoppedTakeAsksNoOlderForm_data()
    {
        QTest::addColumn<bool>("noOptions");
        QTest::newRow("0.14") << false;
        QTest::newRow("0.13") << true;
    }
    void stoppedTakeAsksNoOlderForm()
    {
        QFETCH(bool, noOptions);
        BridgeFixture f;
        QVERIFY(f.ready());
        f.bridge.noOptions = noOptions;
        f.bridge.noResume = !noOptions;
        f.bridge.holdBegin = true;
        QVERIFY(f.ok(u"start"_s));
        QTRY_COMPARE(f.bridge.held(), 1);
        QVERIFY(f.ok(u"stop"_s));
        f.bridge.holdBegin = false;
        f.bridge.release();
        QTest::qWait(300);
        QCOMPARE(f.bridge.calls, QStringList { kTake });
        QVERIFY(!f.mapped());
    }

    void stoppedDuringTheTakeNeverMaps_data()
    {
        QTest::addColumn<QString>("by");
        for (const char *by : { "stop", "input", "lock" })
            QTest::newRow(by) << QString::fromLatin1(by);
    }
    void stoppedDuringTheTakeNeverMaps()
    {
        QFETCH(QString, by);
        BridgeFixture f;
        QVERIFY(f.ready());
        f.bridge.holdBegin = true;
        QSignalSpy sessions(&f.controller, &Controller::sessionChanged);
        QVERIFY(f.ok(u"start"_s));
        QTRY_COMPARE(f.bridge.held(), 1);
        if (by == u"stop"_s)
            QVERIFY(f.ok(u"stop"_s));
        else if (by == u"input"_s)
            f.controller.endByInput();
        else
            f.controller.updateInputs([](PolicyInputs &inputs) { inputs.locked = true; });
        // At once, not when the bridge answers.
        QCOMPARE(f.controller.state(), u"idle"_s);
        QCOMPARE(f.bridge.held(), 1);
        f.bridge.release();
        QTRY_COMPARE(f.bridge.calls, (QStringList { kTake, u"End i1"_s }));
        QTest::qWait(200);
        QCOMPARE(f.bridge.calls.size(), 2);
        QCOMPARE(sessions.size(), 0);
        QVERIFY(!f.mapped());
        QVERIFY(f.sound().isNull());
    }

    void refusedStartHoldsNothing()
    {
        BridgeFixture f;
        QVERIFY(f.ready());
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.locked = true; });
        QCOMPARE(errorOf(command(f.controller, u"start"_s)), u"locked"_s);
        QTest::qWait(200);
        QCOMPARE(f.bridge.calls, QStringList { });
    }

    // Each start has its own interruption: the one that was stopped is ended, the other held.
    void startedAgainDuringTheTake()
    {
        BridgeFixture f;
        QVERIFY(f.ready());
        f.bridge.holdBegin = true;
        QVERIFY(f.ok(u"start"_s));
        QVERIFY(f.ok(u"stop"_s));
        QVERIFY(f.ok(u"start"_s));
        QTRY_COMPARE(f.bridge.held(), 2);
        f.bridge.release();
        QTRY_VERIFY(f.mapped());
        QTRY_COMPARE(f.bridge.calls, (QStringList { kTake, kTake, u"End i1"_s }));
        QCOMPARE(f.sound().toString(), u"free"_s);
        QVERIFY(f.ok(u"stop"_s));
        QTRY_COMPARE(f.bridge.calls.size(), 4);
        QCOMPARE(f.bridge.calls.last(), u"End i2"_s);
    }

    // Asked for while an idle session shows: it goes on showing, now with the sound taken.
    void requestDuringAnIdleSessionTakesToo()
    {
        BridgeFixture f;
        QVERIFY(f.ready());
        f.idle(true);
        QWindow *window = f.window.window();
        QVERIFY(window);
        f.bridge.holdBegin = true;
        QVERIFY(f.ok(u"start"_s));
        QTRY_COMPARE(f.bridge.held(), 1);
        QCOMPARE(f.window.window(), window);
        QCOMPARE(f.controller.shown(), Session::Idle);
        // The user is back: a requested session stays.
        f.idle(false);
        f.bridge.release();
        QTRY_COMPARE(f.sound().toString(), u"free"_s);
        QCOMPARE(f.window.window(), window);
        QCOMPARE(f.controller.shown(), Session::Manual);
        f.controller.endByInput();
        QVERIFY(!f.mapped());
        QTRY_COMPARE(f.bridge.calls, (QStringList { kTake, u"End i1"_s }));
    }

    void bridgeThatLeavesForgetsTheHold()
    {
        BridgeFixture f;
        QVERIFY(f.ready());
        QVERIFY(f.ok(u"start"_s));
        QTRY_COMPARE(f.sound().toString(), u"free"_s);
        f.bridge.unpublish();
        QTRY_VERIFY(f.sound().isNull());
        QVERIFY(f.mapped());
        QVERIFY(f.bridge.publish());
        QTest::qWait(200);
        QVERIFY(f.ok(u"stop"_s));
        QTest::qWait(200);
        QCOMPARE(f.bridge.calls, QStringList { kTake });
    }

    // What an earlier Ambient left behind is ended at start-up, or after a session that was asked
    // for before that; what this one holds is not.
    void startUpEndsWhatWasLeftBehind()
    {
        BridgeFixture f;
        QVERIFY(f.published);
        f.bridge.active = { { { u"id"_s, u"old"_s }, { u"owner"_s, u"ambient"_s } },
            { { u"id"_s, u"other"_s }, { u"owner"_s, u"glance"_s } } };
        QVERIFY(f.ok(u"start"_s));
        QTRY_COMPARE(f.sound().toString(), u"free"_s);
        QTest::qWait(300);
        QCOMPARE(f.bridge.calls, QStringList { kTake });
        QVERIFY(f.ok(u"stop"_s));
        QTRY_COMPARE(f.bridge.calls, (QStringList { kTake, u"End i1"_s, u"List"_s, u"End old"_s }));
    }

    void shutdownEndsWhatIsHeld()
    {
        BridgeFixture f;
        QVERIFY(f.ready());
        QVERIFY(f.ok(u"start"_s));
        QTRY_VERIFY(f.mapped());
        int done = 0;
        f.controller.shutdown([&] { ++done; });
        QVERIFY(!f.mapped());
        // Not before the bridge has confirmed it.
        QCOMPARE(done, 0);
        // Nothing starts any more.
        QCOMPARE(errorOf(command(f.controller, u"start"_s)), u"not_ready"_s);
        f.idle(true);
        QCOMPARE(f.controller.session(), Session::None);
        QTRY_COMPARE(done, 1);
        QCOMPARE(f.bridge.calls, (QStringList { kTake, u"End i1"_s }));
    }

    // Nothing is held yet, so nothing is waited for: the bridge ends what it began when the
    // service's name leaves the bus. An answer before that is still ended.
    void shutdownDuringTheTake()
    {
        BridgeFixture f;
        QVERIFY(f.ready());
        f.bridge.holdBegin = true;
        QVERIFY(f.ok(u"start"_s));
        QTRY_COMPARE(f.bridge.held(), 1);
        int done = 0;
        f.controller.shutdown([&] { ++done; });
        QCOMPARE(done, 1);
        f.bridge.release();
        QTRY_COMPARE(f.bridge.calls, (QStringList { kTake, u"End i1"_s }));
        QVERIFY(!f.mapped());
        QCOMPARE(done, 1);
    }

    void shutdownWithNothingHeldOrAskedTwiceIsAtOnce()
    {
        int done = 0;
        Fixture without;
        without.controller.shutdown([&] { ++done; });
        QCOMPARE(done, 1);
        BridgeFixture f;
        QVERIFY(f.ready());
        QVERIFY(f.ok(u"start"_s));
        QTRY_VERIFY(f.mapped());
        f.bridge.silentEnd = true;
        f.controller.shutdown([&] { ++done; });
        QTest::qWait(200);
        QCOMPARE(done, 1);
        f.controller.shutdown([&] { ++done; });
        QCOMPARE(done, 2);
        QCOMPARE(f.bridge.calls, (QStringList { kTake, u"End i1"_s }));
    }
};

QTEST_MAIN(TestController)
#include "test_controller.moc"
