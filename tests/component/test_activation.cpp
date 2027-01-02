// The controller fed by the real watchers against fakes on a private bus, and a fake idle source.
#include "activation.h"
#include "controller.h"
#include "fakeclock.h"
#include "fakecomponent.h"
#include "fakedisplay.h"
#include "fakeidlesource.h"
#include "fakemprisplayer.h"
#include "fakepolicyagent.h"
#include "fakescreensaver.h"
#include "settingsstore.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

struct Fixture {
    explicit Fixture(bool available = true)
    {
        idle.isAvailable = available;
        activation
            = std::make_unique<Activation>(controller, idle, clock, QDBusConnection::sessionBus());
    }
    QTemporaryDir temp;
    SettingsStore store { temp.filePath(u"config"_s) };
    Controller controller { store, u"1.2.3"_s };
    fake::FakeIdleSource idle;
    fake::FakeClock clock;
    std::unique_ptr<Activation> activation;
    int requests = 0;

    QString run(const QString &command)
    {
        const QJsonObject reply = QJsonDocument::fromJson(
            controller.execute(QJsonDocument(
                QJsonObject { { u"id"_s, u"r%1"_s.arg(++requests) }, { u"command"_s, command } })
                    .toJson(QJsonDocument::Compact)))
                                      .object();
        return reply.value(u"ok"_s).toBool()
            ? u"ok"_s
            : reply.value(u"error"_s).toObject().value(u"code"_s).toString();
    }
    void change(const QJsonObject &values)
    {
        QJsonObject all = controller.settings().toJson();
        for (auto it = values.begin(); it != values.end(); ++it)
            all.insert(it.key(), it.value());
        QVERIFY(controller.applySettings(settingsFromJson(all, { })));
    }
};

enum Blocking {
    Disabled,
    Inhibited,
    VideoPlaying,
    VideoPausedRecently,
    GlanceInteractive,
    GlanceFullscreen,
    AssistBusy,
    Locked,
};

} // namespace

class TestActivation : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void cleanup() { QDBusConnection::disconnectFromBus(u"agent"_s); }

    void idleStartsASession()
    {
        Fixture f;
        QCOMPARE(f.idle.watches, 1);
        QCOMPARE(f.idle.timeout, std::chrono::milliseconds(300000));
        QCOMPARE(f.idle.mode, IdleMode::HonourInhibitors);
        f.idle.setIdle(true);
        QCOMPARE(f.controller.session(), Session::Idle);
        QCOMPARE(f.controller.state(), u"active"_s);
    }

    void resumedEndsAnIdleSession()
    {
        Fixture f;
        f.idle.setIdle(true);
        f.idle.setIdle(false);
        QCOMPARE(f.controller.session(), Session::None);
    }

    void inputDoesNotRestartUntilNewIdle()
    {
        Fixture f;
        fake::FakeComponent glance(u"org.bigscreen.Glance"_s);
        QVERIFY(glance.publish());
        f.idle.setIdle(true);
        QCOMPARE(f.controller.session(), Session::Idle);
        f.controller.endByInput();
        QCOMPARE(f.controller.session(), Session::None);
        // Something else changes while the compositor has not reported the input yet.
        glance.setState(u"background"_s);
        QTRY_COMPARE(f.controller.inputs().glanceState, u"background"_s);
        QCOMPARE(f.controller.session(), Session::None);
        f.idle.setIdle(false);
        f.idle.setIdle(true);
        QCOMPARE(f.controller.session(), Session::Idle);
    }

    void eachBlockerPreventsStart_data()
    {
        QTest::addColumn<int>("blocking");
        QTest::newRow("disabled") << int(Disabled);
        QTest::newRow("inhibited") << int(Inhibited);
        QTest::newRow("video playing") << int(VideoPlaying);
        QTest::newRow("video paused < timeout") << int(VideoPausedRecently);
        QTest::newRow("glance interactive") << int(GlanceInteractive);
        QTest::newRow("glance fullscreen") << int(GlanceFullscreen);
        QTest::newRow("assist busy") << int(AssistBusy);
        QTest::newRow("locked") << int(Locked);
    }

    void eachBlockerPreventsStart()
    {
        QFETCH(int, blocking);
        Fixture f;
        fake::FakePolicyAgent agent;
        fake::FakeMprisPlayer video(u"vlc"_s);
        fake::FakeComponent glance(u"org.bigscreen.Glance"_s);
        fake::FakeComponent assist(u"org.bigscreen.Assist"_s);
        fake::FakeScreenSaver saver;
        const PolicyInputs &inputs = f.controller.inputs();
        switch (blocking) {
        case Disabled:
            f.change({ { u"enabled"_s, false } });
            break;
        case Inhibited:
            agent.entries = { { u"idle"_s, u"org.example.Player"_s, u"playing"_s, u"block"_s, 0 } };
            QVERIFY(agent.publish(
                QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"agent"_s)));
            QTRY_VERIFY(inputs.inhibited);
            break;
        case VideoPlaying:
        case VideoPausedRecently:
            video.status = blocking == VideoPlaying ? u"Playing"_s : u"Paused"_s;
            QVERIFY(video.publish());
            QTRY_COMPARE(inputs.players.size(), 1);
            QTRY_COMPARE(inputs.players.first().status,
                blocking == VideoPlaying ? Playback::Playing : Playback::Paused);
            break;
        case GlanceInteractive:
        case GlanceFullscreen:
            glance.state = blocking == GlanceInteractive ? u"interactive"_s : u"fullscreen"_s;
            QVERIFY(glance.publish());
            QTRY_COMPARE(inputs.glanceState, glance.state);
            break;
        case AssistBusy:
            assist.state = u"listening"_s;
            QVERIFY(assist.publish());
            QTRY_COMPARE(inputs.assistState, u"listening"_s);
            break;
        case Locked:
            saver.active = true;
            QVERIFY(saver.publish());
            QTRY_VERIFY(inputs.locked);
            break;
        }
        f.idle.setIdle(true);
        QCOMPARE(f.controller.session(), Session::None);
        if (blocking == GlanceInteractive) {
            // The blocker gone, the idle user gets Ambient after the whole idle time again.
            glance.setState(u"idle"_s);
            QTRY_COMPARE(f.controller.inputs().glanceState, u"idle"_s);
            QCOMPARE(f.controller.session(), Session::None);
            f.clock.advance(300000);
            f.activation->refreshPlayers();
            QCOMPARE(f.controller.session(), Session::Idle);
        }
    }

    // A film plays longer than the idle time: the compositor reports idle while it plays.
    // When it ends, the user gets the whole idle time again, counted from the end.
    void playbackEndGivesTheWholeIdleTimeAgain_data()
    {
        QTest::addColumn<bool>("vanish");
        QTest::newRow("stopped") << false;
        QTest::newRow("player gone without stopping") << true;
    }

    void playbackEndGivesTheWholeIdleTimeAgain()
    {
        QFETCH(bool, vanish);
        Fixture f;
        f.change({ { u"idle_timeout"_s, 180 } });
        fake::FakeMprisPlayer video(u"stremio"_s);
        video.status = u"Playing"_s;
        QVERIFY(video.publish());
        QTRY_COMPARE(f.controller.inputs().players.size(), 1);
        QTRY_COMPARE(f.controller.inputs().players.first().status, Playback::Playing);
        f.clock.advance(180000);
        f.idle.setIdle(true);
        QCOMPARE(f.controller.session(), Session::None);
        f.clock.advance(2 * 3600 * 1000);
        if (vanish) {
            video.unpublish();
            QTRY_VERIFY(f.controller.inputs().players.isEmpty());
        } else {
            video.setStatus(u"Stopped"_s);
            QTRY_COMPARE(f.controller.inputs().players.first().status, Playback::Stopped);
        }
        QCOMPARE(f.controller.session(), Session::None);
        QVERIFY(f.activation->recheckTimer().isActive());
        QCOMPARE(f.activation->recheckTimer().interval(), 181000);
        f.clock.advance(179000);
        f.activation->refreshPlayers();
        QCOMPARE(f.controller.session(), Session::None);
        f.clock.advance(1000);
        f.activation->refreshPlayers();
        QCOMPARE(f.controller.session(), Session::Idle);
        QVERIFY(!f.activation->recheckTimer().isActive());
    }

    // A key after the end of playback: the idle time counts from the key, as the compositor
    // reports it.
    void inputAfterPlaybackCountsFromTheInput()
    {
        Fixture f;
        fake::FakeMprisPlayer video(u"vlc"_s);
        video.status = u"Playing"_s;
        QVERIFY(video.publish());
        QTRY_COMPARE(f.controller.inputs().players.size(), 1);
        QTRY_COMPARE(f.controller.inputs().players.first().status, Playback::Playing);
        f.idle.setIdle(true);
        video.setStatus(u"Stopped"_s);
        QTRY_COMPARE(f.controller.inputs().players.first().status, Playback::Stopped);
        f.clock.advance(100000);
        f.idle.setIdle(false);
        f.clock.advance(300000);
        f.idle.setIdle(true);
        QCOMPARE(f.controller.session(), Session::Idle);
    }

    // Several holds overlap: the idle time counts from the last one to let go.
    void overlappingHoldsCountFromTheLast()
    {
        Fixture f;
        fake::FakePolicyAgent agent;
        agent.entries = { { u"idle"_s, u"org.example.Player"_s, u"playing"_s, u"block"_s, 0 } };
        QVERIFY(
            agent.publish(QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"agent"_s)));
        QTRY_VERIFY(f.controller.inputs().inhibited);
        fake::FakeMprisPlayer video(u"vlc"_s);
        video.status = u"Playing"_s;
        QVERIFY(video.publish());
        QTRY_COMPARE(f.controller.inputs().players.size(), 1);
        QTRY_COMPARE(f.controller.inputs().players.first().status, Playback::Playing);
        f.idle.setIdle(true);
        video.setStatus(u"Stopped"_s);
        QTRY_COMPARE(f.controller.inputs().players.first().status, Playback::Stopped);
        QVERIFY(!f.activation->recheckTimer().isActive());
        f.clock.advance(600000);
        agent.announce({ });
        QTRY_VERIFY(!f.controller.inputs().inhibited);
        QCOMPARE(f.controller.session(), Session::None);
        QCOMPARE(f.activation->recheckTimer().interval(), 301000);
        f.clock.advance(300000);
        f.activation->refreshPlayers();
        QCOMPARE(f.controller.session(), Session::Idle);
    }

    // A paused film: the idle time counts from the pause, and the paused-video wait still holds.
    void pausedFilmCountsFromThePause()
    {
        Fixture f;
        f.change({ { u"paused_video_timeout"_s, 60 } });
        fake::FakeMprisPlayer video(u"vlc"_s);
        video.status = u"Playing"_s;
        QVERIFY(video.publish());
        QTRY_COMPARE(f.controller.inputs().players.size(), 1);
        QTRY_COMPARE(f.controller.inputs().players.first().status, Playback::Playing);
        f.idle.setIdle(true);
        video.setStatus(u"Paused"_s);
        QTRY_COMPARE(f.controller.inputs().players.first().status, Playback::Paused);
        QCOMPARE(f.activation->recheckTimer().interval(), 61000);
        f.clock.advance(61000);
        f.activation->refreshPlayers();
        QCOMPARE(f.controller.session(), Session::None);
        QCOMPARE(f.activation->recheckTimer().interval(), 240000);
        f.clock.advance(239000);
        f.activation->refreshPlayers();
        QCOMPARE(f.controller.session(), Session::Idle);
    }

    // `start` still starts at once while the idle time runs again.
    void startWorksWhileTheIdleTimeRunsAgain()
    {
        Fixture f;
        fake::FakeMprisPlayer video(u"vlc"_s);
        video.status = u"Playing"_s;
        QVERIFY(video.publish());
        QTRY_COMPARE(f.controller.inputs().players.size(), 1);
        QTRY_COMPARE(f.controller.inputs().players.first().status, Playback::Playing);
        f.idle.setIdle(true);
        video.setStatus(u"Stopped"_s);
        QTRY_COMPARE(f.controller.inputs().players.first().status, Playback::Stopped);
        QCOMPARE(f.controller.session(), Session::None);
        QCOMPARE(f.run(u"start"_s), u"ok"_s);
        QCOMPARE(f.controller.session(), Session::Manual);
    }

    void pausedVideoRecheckTimerStartsLater()
    {
        Fixture f;
        QVERIFY(!f.activation->recheckTimer().isActive());
        fake::FakeMprisPlayer video(u"vlc"_s);
        video.status = u"Paused"_s;
        QVERIFY(video.publish());
        QTRY_VERIFY(f.activation->recheckTimer().isActive());
        QCOMPARE(f.activation->recheckTimer().interval(), 301000);
        f.idle.setIdle(true);
        QCOMPARE(f.controller.session(), Session::None);
        f.clock.advance(secondsUntilRecheck(f.controller.inputs()) * 1000);
        f.activation->refreshPlayers();
        QCOMPARE(f.controller.session(), Session::Idle);
        QVERIFY(!f.activation->recheckTimer().isActive());
    }

    void lockEndsManualSession()
    {
        Fixture f;
        fake::FakeScreenSaver saver;
        QVERIFY(saver.publish());
        QTest::qWait(100);
        QCOMPARE(f.run(u"start"_s), u"ok"_s);
        QCOMPARE(f.controller.session(), Session::Manual);
        saver.setActive(true);
        QTRY_COMPARE(f.controller.state(), u"idle"_s);
        QCOMPARE(f.run(u"start"_s), u"locked"_s);
        // Unlocked, it stays off until started or idle again.
        saver.setActive(false);
        QTRY_VERIFY(!f.controller.inputs().locked);
        QCOMPARE(f.controller.session(), Session::None);
        QCOMPARE(f.run(u"start"_s), u"ok"_s);
    }

    void lockEndsIdleSession()
    {
        Fixture f;
        fake::FakeScreenSaver saver;
        QVERIFY(saver.publish());
        f.idle.setIdle(true);
        QCOMPARE(f.controller.session(), Session::Idle);
        saver.setActive(true);
        QTRY_COMPARE(f.controller.session(), Session::None);
    }

    // Without outputs the compositor still reports idle: that is not the user being away.
    void aFilmWithTheDisplayKeepsAmbientAway()
    {
        Fixture f;
        fake::FakeDisplay display;
        QVERIFY(display.publish());
        display.setInUse(true);
        QTRY_VERIFY(f.controller.inputs().displayTaken);
        f.idle.setIdle(true);
        f.clock.advance(2 * 3600 * 1000);
        f.activation->refreshPlayers();
        QCOMPARE(f.controller.session(), Session::None);
        QVERIFY(!f.activation->recheckTimer().isActive());
        // Back on the desktop, the user gets the whole idle time again.
        display.setInUse(false);
        QTRY_VERIFY(!f.controller.inputs().displayTaken);
        QCOMPARE(f.controller.session(), Session::None);
        QCOMPARE(f.activation->recheckTimer().interval(), 301000);
        f.clock.advance(300000);
        f.activation->refreshPlayers();
        QCOMPARE(f.controller.session(), Session::Idle);
        QCOMPARE(display.calls, QStringList { });
    }

    void aFilmThatTakesTheDisplayEndsEverySession()
    {
        Fixture f;
        fake::FakeDisplay display;
        QVERIFY(display.publish());
        QTest::qWait(100);
        f.idle.setIdle(true);
        QCOMPARE(f.controller.session(), Session::Idle);
        display.setInUse(true);
        QTRY_COMPARE(f.controller.session(), Session::None);
        display.setInUse(false);
        QTRY_VERIFY(!f.controller.inputs().displayTaken);
        QCOMPARE(f.run(u"start"_s), u"ok"_s);
        QCOMPARE(f.controller.shown(), Session::Manual);
        display.setInUse(true);
        QTRY_COMPARE(f.controller.session(), Session::None);
        QCOMPARE(display.calls, QStringList { });
    }

    void startDuringAFilmAsksForTheDisplayFirst()
    {
        Fixture f;
        fake::FakeDisplay display;
        display.inUse = true;
        display.holdYield = true;
        QVERIFY(display.publish());
        QTRY_VERIFY(f.controller.inputs().displayTaken);
        QCOMPARE(f.run(u"start"_s), u"ok"_s);
        QTRY_COMPARE(display.held(), 1);
        // Other news meanwhile, and a second start: the same session goes on waiting.
        f.activation->refreshPlayers();
        QCOMPARE(f.run(u"start"_s), u"ok"_s);
        QCOMPARE(f.controller.session(), Session::Manual);
        QCOMPARE(f.controller.shown(), Session::None);
        display.giveBack();
        QTRY_COMPARE(f.controller.shown(), Session::Manual);
        QVERIFY(!f.controller.inputs().displayTaken);
        QCOMPARE(f.run(u"stop"_s), u"ok"_s);
        // The film stays paused.
        QTRY_COMPARE(display.calls,
            (QStringList { uR"(Yield ambient start {"resume":false})"_s,
                uR"(EndYield y1 {"resume":false})"_s }));
    }

    void stoppedWhileTheFilmGivesWayNeverShows()
    {
        Fixture f;
        fake::FakeDisplay display;
        display.inUse = true;
        display.holdYield = true;
        QVERIFY(display.publish());
        QTRY_VERIFY(f.controller.inputs().displayTaken);
        QCOMPARE(f.run(u"start"_s), u"ok"_s);
        QTRY_COMPARE(display.held(), 1);
        QCOMPARE(f.run(u"stop"_s), u"ok"_s);
        display.giveBack();
        QTRY_COMPARE(display.calls.size(), 2);
        QCOMPARE(f.controller.session(), Session::None);
        QCOMPARE(f.controller.shown(), Session::None);
    }

    void aFilmThatKeepsTheDisplayEndsTheRequest()
    {
        Fixture f;
        fake::FakeDisplay display;
        display.inUse = true;
        display.comesBack = false;
        QVERIFY(display.publish());
        QTRY_VERIFY(f.controller.inputs().displayTaken);
        QTest::ignoreMessage(QtWarningMsg, "the film did not give the display back");
        QCOMPARE(f.run(u"start"_s), u"ok"_s);
        QTRY_COMPARE(f.controller.session(), Session::None);
        QCOMPARE(f.controller.shown(), Session::None);
        QTRY_COMPARE(display.calls.size(), 2);
    }

    void videoStartEndsIdleSession()
    {
        Fixture f;
        fake::FakeMprisPlayer video(u"vlc"_s);
        QVERIFY(video.publish());
        QTRY_COMPARE(f.controller.inputs().players.size(), 1);
        f.idle.setIdle(true);
        QCOMPARE(f.controller.session(), Session::Idle);
        video.setStatus(u"Playing"_s);
        QTRY_COMPARE(f.controller.session(), Session::None);
    }

    void musicDoesNotEndIdleSession()
    {
        Fixture f;
        fake::FakeMprisPlayer music(u"sendspin"_s);
        QVERIFY(music.publish());
        QTRY_COMPARE(f.controller.inputs().players.size(), 1);
        QCOMPARE(f.controller.inputs().players.first().kind, PlayerKind::Music);
        f.idle.setIdle(true);
        music.setStatus(u"Playing"_s);
        QTRY_COMPARE(f.controller.inputs().players.first().status, Playback::Playing);
        QCOMPARE(f.controller.session(), Session::Idle);
    }

    void timeoutChangeRewatches()
    {
        Fixture f;
        f.idle.setIdle(true);
        QCOMPARE(f.controller.session(), Session::Idle);
        f.change({ { u"idle_timeout"_s, 600 } });
        QCOMPARE(f.idle.watches, 2);
        QCOMPARE(f.idle.timeout, std::chrono::milliseconds(600000));
        // A new watch starts with the user present.
        QVERIFY(!f.controller.inputs().idle);
        QCOMPARE(f.controller.session(), Session::None);
        f.change({ { u"idle_source"_s, u"input_only"_s } });
        QCOMPARE(f.idle.watches, 3);
        QCOMPARE(f.idle.mode, IdleMode::InputOnly);
        // Other settings do not touch the watch.
        f.change({ { u"interval"_s, 60 } });
        QCOMPARE(f.idle.watches, 3);
    }

    void ignoredInhibitorsFollowSettings()
    {
        Fixture f;
        fake::FakePolicyAgent agent;
        agent.entries = { { u"idle"_s, u"org.example.Player"_s, u"playing"_s, u"block"_s, 0 } };
        QVERIFY(
            agent.publish(QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"agent"_s)));
        QTRY_VERIFY(f.controller.inputs().inhibited);
        f.change({ { u"ignored_inhibitors"_s, QJsonArray { u"org.example.Player"_s } } });
        QVERIFY(!f.controller.inputs().inhibited);
    }

    void unavailableIdleSourceStillAllowsManualStart()
    {
        QTest::ignoreMessage(
            QtWarningMsg, "the compositor offers no idle notifications; only manual starts");
        Fixture f(false);
        QCOMPARE(f.run(u"start"_s), u"ok"_s);
        QCOMPARE(f.controller.session(), Session::Manual);
    }
};

QTEST_GUILESS_MAIN(TestActivation)
#include "test_activation.moc"
