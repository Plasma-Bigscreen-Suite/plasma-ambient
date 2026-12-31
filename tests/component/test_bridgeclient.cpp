// What Ambient asks of the bridge, against a fake bridge on a private bus.
#include "bridgeclient.h"
#include "fakebridge.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QtTest>

#include <memory>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

const QString kAll = uR"(Begin ambient test {"release_audio":true,"resume":true})"_s;
const QString kReleaseOnly = uR"(Begin ambient test {"release_audio":true})"_s;
const QString kPlain = u"Begin ambient test"_s;

// One take: how often it was answered, and the last answer.
struct Asked {
    bool wanted = true;
    int answers = 0;
    std::optional<Hold> hold;
};

void ask(BridgeClient &client, Asked &asked)
{
    client.take(
        u"test"_s, [&asked] { return asked.wanted; },
        [&asked](std::optional<Hold> hold) {
            ++asked.answers;
            asked.hold = std::move(hold);
        });
}

// For a take that is answered before its time is up.
std::optional<Hold> takeOnce(BridgeClient &client)
{
    const auto asked = std::make_shared<Asked>();
    client.take(
        u"test"_s, [asked] { return asked->wanted; },
        [asked](std::optional<Hold> hold) {
            ++asked->answers;
            asked->hold = std::move(hold);
        });
    return QTest::qWaitFor([&] { return asked->answers > 0; }, 10000) ? asked->hold : std::nullopt;
}

QJsonObject entry(const QString &id, const QString &owner)
{
    return { { u"id"_s, id }, { u"owner"_s, owner } };
}

// A client that has found the bridge: its question at start-up has been asked and is forgotten.
struct Fixture {
    explicit Fixture(int timeoutMs = 1500, int takeTimeoutMs = 4500)
        : client(QDBusConnection::sessionBus(), timeoutMs, takeTimeoutMs)
    {
    }
    fake::FakeBridge bridge;
    bool published = bridge.publish();
    BridgeClient client;
    QSignalSpy unsettled { &client, &BridgeClient::reconcileNeeded };

    bool ready()
    {
        const bool found
            = published && QTest::qWaitFor([this] { return unsettled.size() == 1; }, 5000);
        unsettled.clear();
        return found;
    }
};

} // namespace

class TestBridgeClient : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void withoutTheBridgeNothingHappens()
    {
        BridgeClient client(QDBusConnection::sessionBus());
        QSignalSpy unsettled(&client, &BridgeClient::reconcileNeeded);
        QElapsedTimer timer;
        timer.start();
        QVERIFY(!takeOnce(client));
        QVERIFY(timer.elapsed() < 1000);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"did not confirm the end"_s));
        bool ended = false;
        client.end(u"x"_s, [&] { ended = true; });
        QTRY_VERIFY(ended);
        QCOMPARE(unsettled.size(), 0);
    }

    void takeAndEnd()
    {
        Fixture f;
        QVERIFY(f.ready());
        const auto hold = takeOnce(f.client);
        QVERIFY(hold);
        QCOMPARE(hold->id, u"i1"_s);
        QVERIFY(hold->options);
        bool ended = false;
        f.client.end(hold->id, [&] { ended = true; });
        QTRY_VERIFY(ended);
        QCOMPARE(f.bridge.calls, (QStringList { kAll, u"End i1"_s }));
        QCOMPARE(f.unsettled.size(), 0);
    }

    void outputFromThePlayers_data()
    {
        QTest::addColumn<QJsonArray>("released");
        QTest::addColumn<QString>("output");
        const QJsonValue null(QJsonValue::Null);
        QTest::newRow("nothing plays") << QJsonArray() << u"free"_s;
        QTest::newRow("closed") << QJsonArray { true, true } << u"free"_s;
        QTest::newRow("not confirmed") << QJsonArray { false, null, true } << u"busy"_s;
        QTest::newRow("cannot tell") << QJsonArray { true, null } << u"unknown"_s;
    }
    void outputFromThePlayers()
    {
        QFETCH(QJsonArray, released);
        QFETCH(QString, output);
        Fixture f;
        f.bridge.released = released;
        const auto hold = takeOnce(f.client);
        QVERIFY(hold);
        QCOMPARE(outputName(hold->output), output);
    }

    void olderBridges()
    {
        Fixture f;
        QVERIFY(f.ready());
        // Bridge 0.14: once more without `resume`.
        f.bridge.noResume = true;
        f.bridge.released = { true };
        auto hold = takeOnce(f.client);
        QVERIFY(hold && hold->options);
        QCOMPARE(outputName(hold->output), u"free"_s);
        QCOMPARE(f.bridge.calls, (QStringList { kAll, kReleaseOnly }));
        // Bridge 0.13: the plain Begin, which confirms nothing.
        f.bridge.calls.clear();
        f.bridge.noOptions = true;
        hold = takeOnce(f.client);
        QVERIFY(hold && !hold->options);
        QCOMPARE(hold->id, u"i2"_s);
        QCOMPARE(outputName(hold->output), u"unknown"_s);
        QCOMPARE(f.bridge.calls, (QStringList { kAll, kPlain }));
        QCOMPARE(f.unsettled.size(), 0);
    }

    void anyOtherErrorIsNotRepeated_data()
    {
        QTest::addColumn<QString>("error");
        QTest::addColumn<QStringList>("begins");
        QTest::addColumn<int>("reconciles");
        // Tried once more, not twice. It says that nothing was started.
        QTest::newRow("invalid") << u"org.freedesktop.DBus.Error.InvalidArgs"_s
                                 << QStringList { kAll, kReleaseOnly } << 0;
        QTest::newRow("owner") << u"org.bigscreen.Bridge.Error.UnknownOwner"_s
                               << QStringList { kAll } << 1;
        QTest::newRow("failed") << u"org.freedesktop.DBus.Error.Failed"_s << QStringList { kAll }
                                << 1;
        // Nothing was started, for certain.
        QTest::newRow("busy") << u"org.bigscreen.Bridge.Error.Busy"_s << QStringList { kAll } << 0;
    }
    void anyOtherErrorIsNotRepeated()
    {
        QFETCH(QString, error);
        QFETCH(QStringList, begins);
        QFETCH(int, reconciles);
        Fixture f;
        QVERIFY(f.ready());
        f.bridge.beginError = error;
        Asked asked;
        ask(f.client, asked);
        QTRY_COMPARE(asked.answers, 1);
        QVERIFY(!asked.hold);
        QCOMPARE(f.bridge.calls, begins);
        // As after a timeout: not looked up while the take is wanted.
        QCOMPARE(f.unsettled.size(), 0);
        asked.wanted = false;
        f.client.lookUpAbandoned();
        QCOMPARE(f.unsettled.size(), reconciles);
        f.client.lookUpAbandoned();
        QCOMPARE(f.unsettled.size(), reconciles);
    }

    // An answer without a usable id: something may have begun, so the bridge is asked.
    void answersThatAreNotUnderstood()
    {
        Fixture f;
        QVERIFY(f.ready());
        for (const QString &reply : { u"not json"_s, u"{}"_s }) {
            f.bridge.beginReply = reply;
            Asked asked;
            ask(f.client, asked);
            QTRY_COMPARE(asked.answers, 1);
            QVERIFY(!asked.hold);
            asked.wanted = false;
            f.client.lookUpAbandoned();
        }
        QCOMPARE(f.unsettled.size(), 2);
    }

    // No second Begin after a timeout, and no List while the take is wanted; the late answer is
    // given to who asked.
    void lateAnswerIsGivenToWhoAsked()
    {
        Fixture f(1500, 300);
        QVERIFY(f.ready());
        f.bridge.holdBegin = true;
        Asked asked;
        ask(f.client, asked);
        QTRY_COMPARE(asked.answers, 1);
        QVERIFY(!asked.hold);
        f.client.lookUpAbandoned(); // it is not
        QCOMPARE(f.unsettled.size(), 0);
        f.bridge.release();
        QTRY_COMPARE(asked.answers, 2);
        QVERIFY(asked.hold);
        QCOMPARE(asked.hold->id, u"i1"_s);
        QCOMPARE(f.unsettled.size(), 0);
        QCOMPARE(f.bridge.calls, QStringList { kAll });
    }

    // Not wanted any more: looked up at once, and once.
    void abandonedTakeIsLookedUpOnce()
    {
        Fixture f(1500, 300);
        QVERIFY(f.ready());
        f.bridge.holdBegin = true;
        Asked asked;
        ask(f.client, asked);
        QTRY_COMPARE(asked.answers, 1);
        asked.wanted = false;
        f.client.lookUpAbandoned();
        QCOMPARE(f.unsettled.size(), 1);
        f.client.lookUpAbandoned();
        QCOMPARE(f.unsettled.size(), 1);
    }

    // A late refusal brings no hold: one that is wanted is still looked up afterwards.
    void lateRefusal_data()
    {
        QTest::addColumn<bool>("wanted");
        QTest::newRow("wanted") << true;
        QTest::newRow("not wanted") << false;
    }
    void lateRefusal()
    {
        QFETCH(bool, wanted);
        Fixture f(1500, 300);
        QVERIFY(f.ready());
        f.bridge.holdBegin = true;
        f.bridge.beginError = u"org.freedesktop.DBus.Error.UnknownMethod"_s;
        Asked asked;
        asked.wanted = wanted;
        ask(f.client, asked);
        QTRY_COMPARE(asked.answers, 1);
        QCOMPARE(f.unsettled.size(), wanted ? 0 : 1);
        f.bridge.release();
        QTest::qWait(200);
        QCOMPARE(asked.answers, 1);
        QCOMPARE(f.bridge.calls, QStringList { kAll });
        asked.wanted = false;
        f.client.lookUpAbandoned();
        QCOMPARE(f.unsettled.size(), 1);
    }

    // The deadlines of the contract, on a client made as the service makes it.
    void deadlinesOfTheContract()
    {
        QCOMPARE(kTakeTimeoutMs, 4500);
        QCOMPARE(kPlainTimeoutMs, 1500);
        QCOMPARE(kEndTimeoutMs, 5000);
        fake::FakeBridge bridge;
        bridge.holdBegin = true;
        bridge.silentEnd = true;
        QVERIFY(bridge.publish());
        BridgeClient client(QDBusConnection::sessionBus());
        Asked asked;
        QElapsedTimer timer;
        timer.start();
        ask(client, asked);
        QTRY_COMPARE_WITH_TIMEOUT(asked.answers, 1, 15000);
        // Up to twice as long on a busy machine; never sooner.
        QVERIFY2(timer.elapsed() >= 4490 && timer.elapsed() < 9000,
            qPrintable(QString::number(timer.elapsed())));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"did not confirm the end"_s));
        bool ended = false;
        timer.restart();
        client.end(u"x"_s, [&] { ended = true; });
        QTRY_VERIFY_WITH_TIMEOUT(ended, 15000);
        // Qt's own timer for a call may be 5 % early.
        QVERIFY2(timer.elapsed() >= 4700 && timer.elapsed() < 10000,
            qPrintable(QString::number(timer.elapsed())));
    }

    void reconcileEndsOnlyOurOwnUnknownOnes()
    {
        Fixture f;
        QVERIFY(f.ready());
        f.bridge.silentEnd = true;
        f.client.end(u"going"_s, [] { });
        QTRY_COMPARE(f.bridge.calls.size(), 1);
        f.bridge.active = { entry(u"held"_s, u"ambient"_s), entry(u"lost"_s, u"ambient"_s),
            entry(u"going"_s, u"ambient"_s), entry(u"cast"_s, u"cast"_s), { },
            entry({ }, u"ambient"_s) };
        f.client.reconcile({ u"held"_s });
        QTRY_COMPARE(f.bridge.calls, (QStringList { u"End going"_s, u"List"_s, u"End lost"_s }));
        QTest::qWait(100);
        QCOMPARE(f.bridge.calls.size(), 3);
    }

    // An interruption that begins while List is on its way is not taken for a lost one.
    void reconcileStartsOverWhenSomethingBegan()
    {
        Fixture f;
        QVERIFY(f.ready());
        f.bridge.active = { entry(u"lost"_s, u"ambient"_s) };
        f.client.reconcile({ });
        const auto hold = takeOnce(f.client);
        QVERIFY(hold);
        QTRY_COMPARE(f.unsettled.size(), 1);
        QVERIFY(f.bridge.named(u"End"_s).isEmpty());
        f.client.reconcile({ hold->id });
        QTRY_COMPARE(f.bridge.named(u"End"_s), QStringList { u"End lost"_s });
    }

    // One take is given up while another waits for its answer: List is asked only once that id is
    // known too.
    void reconcileWaitsForTheBeginInFlight()
    {
        Fixture f(1500, 3000);
        QVERIFY(f.ready());
        f.bridge.holdBegin = true;
        Asked first;
        Asked second;
        connect(&f.client, &BridgeClient::reconcileNeeded, &f.client, [&] {
            f.client.reconcile(second.hold ? QSet<QString> { second.hold->id } : QSet<QString> { });
        });
        ask(f.client, first);
        first.wanted = false;
        QTRY_COMPARE_WITH_TIMEOUT(first.answers, 1, 10000);
        // The second is asked right after: the first look-up has not been answered yet, or it
        // has, with the first id. Its own id is never ended.
        ask(f.client, second);
        QTRY_COMPARE(f.bridge.held(), 2);
        f.bridge.release();
        QTRY_COMPARE(second.answers, 1);
        QVERIFY(second.hold);
        QCOMPARE(second.hold->id, u"i2"_s);
        QTRY_COMPARE(f.bridge.named(u"End"_s), QStringList { u"End i1"_s });
        QTest::qWait(200);
        QCOMPARE(f.bridge.named(u"End"_s).size(), 1);
    }

    // List failed: asked again when what asked for the next interruption has ended, not at the
    // answer to a Begin or an End.
    void failedListIsAskedAgainLater()
    {
        Fixture f;
        QVERIFY(f.ready());
        f.bridge.refuseList = true;
        f.client.reconcile({ });
        QTRY_COMPARE(f.bridge.calls.size(), 1);
        QTest::qWait(100);
        QCOMPARE(f.unsettled.size(), 0);
        QVERIFY(takeOnce(f.client));
        f.bridge.beginError = u"org.bigscreen.Bridge.Error.Busy"_s;
        QVERIFY(!takeOnce(f.client));
        bool ended = false;
        f.client.end(u"i1"_s, [&] { ended = true; });
        QTRY_VERIFY(ended);
        QCOMPARE(f.unsettled.size(), 0);
        f.client.lookUpAbandoned();
        QCOMPARE(f.unsettled.size(), 1);
        f.client.lookUpAbandoned();
        QCOMPARE(f.unsettled.size(), 1);
    }

    void refusedEndIsLoggedAndNotRepeated()
    {
        Fixture f;
        QVERIFY(f.ready());
        f.bridge.refuseEnd = true;
        QTest::ignoreMessage(
            QtWarningMsg, QRegularExpression(u"did not confirm the end.*Failed"_s));
        bool ended = false;
        f.client.end(u"i1"_s, [&] { ended = true; });
        QTRY_VERIFY(ended);
        // Neither asked for again, nor when List still shows it.
        f.bridge.active = { entry(u"i1"_s, u"ambient"_s), entry(u"lost"_s, u"ambient"_s) };
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"did not confirm the end"_s));
        ended = false;
        f.client.end(u"i1"_s, [&] { ended = true; });
        QVERIFY(ended);
        f.client.reconcile({ });
        QTRY_COMPARE(f.bridge.calls, (QStringList { u"End i1"_s, u"List"_s, u"End lost"_s }));
        QTest::qWait(100);
        QCOMPARE(f.bridge.calls.size(), 3);
        // Another bridge counts anew.
        f.bridge.refuseEnd = false;
        QSignalSpy lost(&f.client, &BridgeClient::ownerLost);
        QVERIFY(f.bridge.publish());
        QTRY_COMPARE(lost.size(), 1);
        f.client.end(u"i1"_s, [] { });
        QTRY_COMPARE(f.bridge.calls.size(), 4);
    }

    void aBridgeThatLeavesForgets()
    {
        Fixture f;
        QVERIFY(f.ready());
        QSignalSpy lost(&f.client, &BridgeClient::ownerLost);
        f.bridge.unpublish();
        QTRY_COMPARE(lost.size(), 1);
        // One that comes back holds nothing of ours.
        QVERIFY(f.bridge.publish());
        QTest::qWait(100);
        QCOMPARE(lost.size(), 1);
        QCOMPARE(f.unsettled.size(), 0);
        QVERIFY(f.bridge.calls.isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestBridgeClient)
#include "test_bridgeclient.moc"
