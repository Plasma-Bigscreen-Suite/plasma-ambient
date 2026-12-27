// What Ambient asks of the bridge, against a fake bridge on a private bus.
#include "bridgeclient.h"
#include "fakebridge.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

const QString kAll = uR"(Begin ambient test {"release_audio":true,"resume":true})"_s;
const QString kReleaseOnly = uR"(Begin ambient test {"release_audio":true})"_s;
const QString kPlain = u"Begin ambient test"_s;

std::optional<Hold> takeOnce(BridgeClient &client)
{
    bool answered = false;
    std::optional<Hold> result;
    client.take(u"test"_s, [&](std::optional<Hold> hold) {
        answered = true;
        result = std::move(hold);
    });
    return QTest::qWaitFor([&] { return answered; }, 10000) ? result : std::nullopt;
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
        // Tried once more, not twice.
        QTest::newRow("invalid") << u"org.freedesktop.DBus.Error.InvalidArgs"_s
                                 << QStringList { kAll, kReleaseOnly } << 1;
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
        QVERIFY(!takeOnce(f.client));
        QCOMPARE(f.bridge.calls, begins);
        QCOMPARE(f.unsettled.size(), reconciles);
    }

    // An answer without a usable id: something may have begun, so the bridge is asked.
    void answersThatAreNotUnderstood()
    {
        Fixture f;
        QVERIFY(f.ready());
        for (const QString &reply : { u"not json"_s, u"{}"_s }) {
            f.bridge.beginReply = reply;
            QVERIFY(!takeOnce(f.client));
        }
        QCOMPARE(f.unsettled.size(), 2);
    }

    // No second Begin after a timeout; when the answer comes after all, what it began is ended.
    void lateAnswerIsLookedUp()
    {
        Fixture f(1500, 300);
        QVERIFY(f.ready());
        connect(&f.client, &BridgeClient::reconcileNeeded, &f.client,
            [&f] { f.client.reconcile({ }); });
        f.bridge.holdBegin = true;
        QElapsedTimer timer;
        timer.start();
        QVERIFY(!takeOnce(f.client));
        QVERIFY(timer.elapsed() >= 290 && timer.elapsed() < 3000);
        QCOMPARE(f.bridge.calls, QStringList { kAll });
        QCOMPARE(f.unsettled.size(), 0);
        f.bridge.release();
        QTRY_COMPARE(f.bridge.calls, (QStringList { kAll, u"List"_s, u"End i1"_s }));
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

    // The late answer of one call arrives while another waits for its own: List is asked only
    // once that id is known too.
    void reconcileWaitsForTheBeginInFlight()
    {
        Fixture f(1500, 400);
        QVERIFY(f.ready());
        f.bridge.holdBegin = true;
        QVERIFY(!takeOnce(f.client));
        QString second;
        connect(&f.client, &BridgeClient::reconcileNeeded, &f.client, [&] {
            QVERIFY(!second.isEmpty());
            f.client.reconcile({ second });
        });
        f.client.take(u"test"_s, [&](std::optional<Hold> hold) { second = hold->id; });
        QTRY_COMPARE(f.bridge.held(), 2);
        f.bridge.release();
        QTRY_COMPARE(f.bridge.named(u"End"_s), QStringList { u"End i1"_s });
        QCOMPARE(second, u"i2"_s);
    }

    // List failed: asked again after the next interruption that begins or ends.
    void failedListIsAskedAgainLater()
    {
        Fixture f;
        QVERIFY(f.ready());
        f.bridge.refuseList = true;
        f.client.reconcile({ });
        QTRY_COMPARE(f.bridge.calls.size(), 1);
        QTest::qWait(100);
        QCOMPARE(f.unsettled.size(), 0);
        f.client.end(u"x"_s, [] { });
        QTRY_COMPARE(f.unsettled.size(), 1);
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
        QTest::qWait(100);
        QCOMPARE(f.bridge.calls, QStringList { u"End i1"_s });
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
