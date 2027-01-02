#include "policy.h"

#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

Q_DECLARE_METATYPE(ambient::Session)
Q_DECLARE_METATYPE(ambient::Blocker)
Q_DECLARE_METATYPE(ambient::PolicyInputs)

namespace {

PlayerSnapshot player(PlayerKind kind, Playback status, qint64 pausedFor = 0)
{
    return { u"org.mpris.MediaPlayer2.x"_s, kind, status, pausedFor };
}

// Everything that allows an idle start.
PolicyInputs ready()
{
    PolicyInputs inputs;
    inputs.enabled = true;
    inputs.idle = true;
    return inputs;
}

} // namespace

class TestPolicy : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void parsesPlaybackStatus()
    {
        QCOMPARE(parsePlayback(u"Playing"_s), Playback::Playing);
        QCOMPARE(parsePlayback(u"Paused"_s), Playback::Paused);
        QCOMPARE(parsePlayback(u"Stopped"_s), Playback::Stopped);
        QCOMPARE(parsePlayback(u"weird"_s), Playback::Stopped);
    }

    void classifiesPlayersByBusName()
    {
        const QStringList music = { u"sendspin"_s, u"Spotify"_s };
        QCOMPARE(classifyPlayer(u"org.mpris.MediaPlayer2.Sendspin.instance42"_s, music),
            PlayerKind::Music);
        QCOMPARE(classifyPlayer(u"org.mpris.MediaPlayer2.spotify"_s, music), PlayerKind::Music);
        QCOMPARE(classifyPlayer(u"org.mpris.MediaPlayer2.chromium.instance3"_s, music),
            PlayerKind::Video);
        QCOMPARE(classifyPlayer(u"sendspin"_s, music), PlayerKind::Music);
    }

    void namesEveryBlocker()
    {
        QCOMPARE(blockerName(Blocker::None), u"none"_s);
        QCOMPARE(blockerName(Blocker::Locked), u"locked"_s);
        QCOMPARE(blockerName(Blocker::Disabled), u"disabled"_s);
        QCOMPARE(blockerName(Blocker::NotIdle), u"not_idle"_s);
        QCOMPARE(blockerName(Blocker::DisplayTaken), u"display_taken"_s);
        QCOMPARE(blockerName(Blocker::Inhibited), u"inhibited"_s);
        QCOMPARE(blockerName(Blocker::VideoPlaying), u"video_playing"_s);
        QCOMPARE(blockerName(Blocker::VideoPaused), u"video_paused"_s);
        QCOMPARE(blockerName(Blocker::Glance), u"glance"_s);
        QCOMPARE(blockerName(Blocker::Assist), u"assist"_s);
        QCOMPARE(blockerName(Blocker::IdleRestarted), u"idle_restarted"_s);
    }

    // The truth table: each row changes one input from `ready()` (or a few, where it matters
    // which one wins) and names the session that must follow from each current session.
    void truthTable_data()
    {
        QTest::addColumn<PolicyInputs>("inputs");
        QTest::addColumn<Session>("current");
        QTest::addColumn<Session>("expected");
        QTest::addColumn<Blocker>("blocker");

        auto row = [](const char *name, PolicyInputs inputs, Session current, Session expected,
                       Blocker blocker) {
            QTest::newRow(name) << inputs << current << expected << blocker;
        };
        PolicyInputs in = ready();
        row("idle, nothing blocks: start", in, Session::None, Session::Idle, Blocker::None);
        row("idle session continues", in, Session::Idle, Session::Idle, Blocker::None);

        in = ready();
        in.enabled = false;
        row("disabled: no idle start", in, Session::None, Session::None, Blocker::Disabled);
        row("disabled ends an idle session", in, Session::Idle, Session::None, Blocker::Disabled);
        row("disabled keeps a manual session", in, Session::Manual, Session::Manual, Blocker::None);

        in = ready();
        in.idle = false;
        row("not idle: no start", in, Session::None, Session::None, Blocker::NotIdle);
        row("input ends an idle session", in, Session::Idle, Session::None, Blocker::NotIdle);
        row("input does not end a manual session here", in, Session::Manual, Session::Manual,
            Blocker::None);

        in = ready();
        in.displayTaken = true;
        row("display taken: no start", in, Session::None, Session::None, Blocker::DisplayTaken);
        row("a film that takes the display ends an idle session", in, Session::Idle, Session::None,
            Blocker::DisplayTaken);
        row("a film that takes the display ends a manual session", in, Session::Manual,
            Session::None, Blocker::DisplayTaken);
        in.displayAsked = true;
        row("a manual session waits for the display", in, Session::Manual, Session::Manual,
            Blocker::None);
        in.displayAsked = false;
        in.startRequested = true;
        row("start asks for the display", in, Session::None, Session::Manual, Blocker::None);
        in.locked = true;
        row("start refused while locked, also with the display taken", in, Session::None,
            Session::None, Blocker::Locked);
        in = ready();
        in.displayTaken = true;
        in.inhibited = true;
        in.players = { player(PlayerKind::Video, Playback::Playing) };
        row("display taken is named before what the film does", in, Session::None, Session::None,
            Blocker::DisplayTaken);

        in = ready();
        in.inhibited = true;
        row("inhibited: no start", in, Session::None, Session::None, Blocker::Inhibited);
        row("inhibition keeps an idle session", in, Session::Idle, Session::Idle, Blocker::None);

        in = ready();
        in.players = { player(PlayerKind::Video, Playback::Playing) };
        row("video playing: no start", in, Session::None, Session::None, Blocker::VideoPlaying);
        row("video playing ends an idle session", in, Session::Idle, Session::None,
            Blocker::VideoPlaying);
        row("video playing keeps a manual session", in, Session::Manual, Session::Manual,
            Blocker::None);

        in = ready();
        in.players = { player(PlayerKind::Music, Playback::Playing) };
        row("music playing allows", in, Session::None, Session::Idle, Blocker::None);

        in = ready();
        in.players = { player(PlayerKind::Video, Playback::Paused, 299) };
        row("video paused recently: no start", in, Session::None, Session::None,
            Blocker::VideoPaused);
        row("paused video keeps an idle session", in, Session::Idle, Session::Idle, Blocker::None);
        in.players = { player(PlayerKind::Video, Playback::Paused, 300) };
        row("video paused long enough allows", in, Session::None, Session::Idle, Blocker::None);
        in.pausedVideoTimeout = 0;
        in.players = { player(PlayerKind::Video, Playback::Paused, 0) };
        row("zero timeout: paused video allows at once", in, Session::None, Session::Idle,
            Blocker::None);

        in = ready();
        in.players = { player(PlayerKind::Video, Playback::Stopped) };
        row("stopped video allows", in, Session::None, Session::Idle, Blocker::None);

        for (const char *state : { "interactive", "fullscreen" }) {
            in = ready();
            in.glanceState = QString::fromLatin1(state);
            row(state, in, Session::None, Session::None, Blocker::Glance);
        }
        in = ready();
        in.glanceState = u"passive"_s;
        row("passive glance allows", in, Session::None, Session::Idle, Blocker::None);
        in = ready();
        in.glanceState = u"fullscreen"_s;
        row("glance above a session keeps it", in, Session::Idle, Session::Idle, Blocker::None);

        in = ready();
        in.assistState = u"listening"_s;
        row("assist busy: no start", in, Session::None, Session::None, Blocker::Assist);
        row("assist above a session keeps it", in, Session::Idle, Session::Idle, Blocker::None);

        // The idle time runs again from the moment the last hold let go.
        in = ready();
        in.idleTimeout = 180;
        in.releasedForMs = 0;
        row("hold just let go: no start", in, Session::None, Session::None, Blocker::IdleRestarted);
        in.releasedForMs = 179999;
        row("idle time not yet passed again: no start", in, Session::None, Session::None,
            Blocker::IdleRestarted);
        row("a running session is not ended by a let-go hold", in, Session::Idle, Session::Idle,
            Blocker::None);
        in.startRequested = true;
        row("start works at once after a hold", in, Session::None, Session::Manual, Blocker::None);
        in.startRequested = false;
        in.releasedForMs = 180000;
        row("idle time passed again: start", in, Session::None, Session::Idle, Blocker::None);
        in.releasedForMs = -1;
        row("nothing ever held: start", in, Session::None, Session::Idle, Blocker::None);
        in.releasedForMs = 10;
        in.idle = false;
        row("not idle is named before the idle time", in, Session::None, Session::None,
            Blocker::NotIdle);
        in.idle = true;
        in.players = { player(PlayerKind::Video, Playback::Paused, 5) };
        row("paused video is named before the idle time", in, Session::None, Session::None,
            Blocker::VideoPaused);

        in = ready();
        in.locked = true;
        row("locked: no start", in, Session::None, Session::None, Blocker::Locked);
        row("lock ends an idle session", in, Session::Idle, Session::None, Blocker::Locked);
        row("lock ends a manual session", in, Session::Manual, Session::None, Blocker::Locked);
        in.startRequested = true;
        row("start refused while locked", in, Session::None, Session::None, Blocker::Locked);

        in = PolicyInputs();
        in.enabled = false;
        in.inhibited = true;
        in.startRequested = true;
        in.players = { player(PlayerKind::Video, Playback::Playing) };
        in.glanceState = u"fullscreen"_s;
        in.assistState = u"responding"_s;
        row("manual start overrides everything but the lock", in, Session::None, Session::Manual,
            Blocker::None);
        row("manual start replaces an idle session", in, Session::Idle, Session::Manual,
            Blocker::None);

        in = PolicyInputs();
        in.enabled = false;
        in.idle = false;
        row("disabled is named before not idle", in, Session::None, Session::None,
            Blocker::Disabled);
        in = ready();
        in.inhibited = true;
        in.players = { player(PlayerKind::Video, Playback::Playing) };
        row("inhibited is named before video", in, Session::None, Session::None,
            Blocker::Inhibited);
        in = ready();
        in.players = { player(PlayerKind::Video, Playback::Paused, 1) };
        in.glanceState = u"fullscreen"_s;
        row("paused video is named before glance", in, Session::None, Session::None,
            Blocker::VideoPaused);
        in = ready();
        in.glanceState = u"interactive"_s;
        in.assistState = u"wake"_s;
        row("glance is named before assist", in, Session::None, Session::None, Blocker::Glance);
        in = ready();
        in.idle = false;
        in.enabled = true;
        in.players = { player(PlayerKind::Video, Playback::Playing) };
        row("not idle is named first for an idle session", in, Session::Idle, Session::None,
            Blocker::NotIdle);
    }

    void truthTable()
    {
        QFETCH(PolicyInputs, inputs);
        QFETCH(Session, current);
        QFETCH(Session, expected);
        QFETCH(Blocker, blocker);
        const Decision decision = decide(inputs, current);
        QCOMPARE(decision.session, expected);
        QCOMPARE(decision.blocker, blocker);
    }

    void recheckWaitsForTheSoonestPausedVideo()
    {
        PolicyInputs inputs = ready();
        QCOMPARE(secondsUntilRecheck(inputs), -1);
        inputs.pausedVideoTimeout = 300;
        inputs.players = { player(PlayerKind::Video, Playback::Paused, 100),
            player(PlayerKind::Video, Playback::Paused, 250),
            player(PlayerKind::Music, Playback::Paused, 0),
            player(PlayerKind::Video, Playback::Playing, 0),
            player(PlayerKind::Video, Playback::Paused, 400) };
        QCOMPARE(secondsUntilRecheck(inputs), 50);
    }

    void recheckWaitsForTheIdleTimeAfterAHold()
    {
        PolicyInputs inputs = ready();
        inputs.idleTimeout = 180;
        inputs.releasedForMs = 0;
        QCOMPARE(secondsUntilRecheck(inputs), 180);
        inputs.releasedForMs = 179001;
        QCOMPARE(secondsUntilRecheck(inputs), 1);
        inputs.releasedForMs = 178999;
        QCOMPARE(secondsUntilRecheck(inputs), 2);
        inputs.releasedForMs = 180000;
        QCOMPARE(secondsUntilRecheck(inputs), -1);
        // The sooner of a paused video and the idle time.
        inputs.releasedForMs = 100000;
        inputs.pausedVideoTimeout = 60;
        inputs.players = { player(PlayerKind::Video, Playback::Paused, 30) };
        QCOMPARE(secondsUntilRecheck(inputs), 30);
        inputs.players = { player(PlayerKind::Video, Playback::Paused, 0) };
        inputs.pausedVideoTimeout = 600;
        QCOMPARE(secondsUntilRecheck(inputs), 80);
        // Nothing to wait for while the user is present or something holds.
        inputs.players = { };
        inputs.idle = false;
        QCOMPARE(secondsUntilRecheck(inputs), -1);
        inputs.idle = true;
        inputs.inhibited = true;
        QCOMPARE(secondsUntilRecheck(inputs), -1);
    }

    void whatHolds()
    {
        PolicyInputs inputs = ready();
        QVERIFY(!held(inputs));
        inputs.players = { player(PlayerKind::Video, Playback::Paused, 1),
            player(PlayerKind::Music, Playback::Playing),
            player(PlayerKind::Video, Playback::Stopped) };
        QVERIFY(!held(inputs));
        inputs.glanceState = u"passive"_s;
        QVERIFY(!held(inputs));
        inputs.locked = true;
        inputs.enabled = false;
        QVERIFY(!held(inputs));

        inputs = ready();
        inputs.displayTaken = true;
        QVERIFY(held(inputs));
        inputs = ready();
        inputs.inhibited = true;
        QVERIFY(held(inputs));
        inputs = ready();
        inputs.players = { player(PlayerKind::Video, Playback::Playing) };
        QVERIFY(held(inputs));
        for (const char *state : { "interactive", "fullscreen" }) {
            inputs = ready();
            inputs.glanceState = QString::fromLatin1(state);
            QVERIFY(held(inputs));
        }
        inputs = ready();
        inputs.assistState = u"listening"_s;
        QVERIFY(held(inputs));
    }

    void holdTrackerCountsFromTheLastLetGo()
    {
        HoldTracker tracker;
        QCOMPARE(tracker.observe(false, 1000), -1);
        QCOMPARE(tracker.observe(false, 5000), -1);
        QCOMPARE(tracker.observe(true, 6000), -1);
        QCOMPARE(tracker.observe(true, 9000), -1);
        QCOMPARE(tracker.observe(false, 10000), 0);
        QCOMPARE(tracker.observe(false, 12500), 2500);
        // Held again: the next let-go counts afresh.
        QCOMPARE(tracker.observe(true, 13000), -1);
        QCOMPARE(tracker.observe(false, 20000), 0);
        QCOMPARE(tracker.observe(false, 21000), 1000);
    }

    void inhibitionsThatCount()
    {
        const QStringList ignored = { u"org.kde.plasmashell"_s };
        QVERIFY(!inhibitionsBlock({ }, ignored));
        const Inhibition shell { u"idle"_s, u"org.kde.plasmashell"_s, u"system-wide"_s, u"block"_s,
            3 };
        const Inhibition sleep { u"sleep"_s, u"firefox"_s, u"download"_s, u"block"_s, 1 };
        const Inhibition allowed { u"idle"_s, u"vlc"_s, u"playing"_s, u"allow"_s, 4 };
        const Inhibition video { u"idle"_s, u"vlc"_s, u"playing"_s, u"block"_s, 4 };
        QVERIFY(!inhibitionsBlock({ shell, sleep, allowed }, ignored));
        QVERIFY(inhibitionsBlock({ shell, video }, ignored));
        QVERIFY(inhibitionsBlock({ shell }, { }));
    }
};

QTEST_GUILESS_MAIN(TestPolicy)
#include "test_policy.moc"
