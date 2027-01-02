#include "displayclient.h"
#include "fakedisplay.h"

#include <QSignalSpy>
#include <QtTest>

#include <optional>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

const QString kYield = uR"(Yield ambient start {"resume":false})"_s;

} // namespace

class TestDisplayClient : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void absentMeansFree()
    {
        DisplayClient client(QDBusConnection::sessionBus());
        QSignalSpy changed(&client, &DisplayClient::takenChanged);
        QTest::qWait(100);
        QVERIFY(!client.taken());
        QCOMPARE(changed.size(), 0);
        client.release();
    }

    void followsTheService()
    {
        fake::FakeDisplay display;
        display.inUse = true;
        QVERIFY(display.publish());
        DisplayClient client(QDBusConnection::sessionBus());
        QSignalSpy changed(&client, &DisplayClient::takenChanged);
        QTRY_VERIFY(client.taken());
        display.setInUse(false);
        QTRY_VERIFY(!client.taken());
        display.announceOthers();
        display.setInUse(true);
        QTRY_VERIFY(client.taken());
        QCOMPARE(changed.size(), 3);
        // Gone: free. Back with a film still there: read again.
        display.unpublish();
        QTRY_VERIFY(!client.taken());
        QVERIFY(display.publish());
        QTRY_VERIFY(client.taken());
        QCOMPARE(display.calls, QStringList { });
    }

    void asksOnceAndGivesItUpOnce()
    {
        fake::FakeDisplay display;
        display.inUse = true;
        QVERIFY(display.publish());
        DisplayClient client(QDBusConnection::sessionBus());
        QTRY_VERIFY(client.taken());
        std::optional<bool> back;
        client.ask([&](bool value) {
            back = value;
            QVERIFY(!client.taken());
        });
        QTRY_VERIFY(back.has_value());
        QVERIFY(*back);
        client.release();
        client.release();
        const QStringList expected { kYield, uR"(EndYield y1 {"resume":false})"_s };
        QTRY_COMPARE(display.calls, expected);
        QTest::qWait(100);
        QCOMPARE(display.calls, expected);
    }

    void aDisplayThatDoesNotComeBack_data()
    {
        QTest::addColumn<bool>("refuse");
        QTest::newRow("in time") << false;
        QTest::newRow("refused") << true;
    }

    void aDisplayThatDoesNotComeBack()
    {
        QFETCH(bool, refuse);
        fake::FakeDisplay display;
        display.inUse = true;
        display.comesBack = false;
        display.refuse = refuse;
        QVERIFY(display.publish());
        DisplayClient client(QDBusConnection::sessionBus());
        QTRY_VERIFY(client.taken());
        std::optional<bool> back;
        QTest::ignoreMessage(QtWarningMsg, "the film did not give the display back");
        client.ask([&](bool value) { back = value; });
        QTRY_VERIFY(back.has_value());
        QVERIFY(!*back);
        QVERIFY(client.taken());
        client.release();
        QTest::qWait(100);
        QCOMPARE(display.calls.size(), refuse ? 1 : 2);
    }

    void anAnswerThatIsNotWantedAnyMoreIsGivenUp()
    {
        fake::FakeDisplay display;
        display.inUse = true;
        display.holdYield = true;
        QVERIFY(display.publish());
        DisplayClient client(QDBusConnection::sessionBus());
        QTRY_VERIFY(client.taken());
        bool told = false;
        client.ask([&](bool) { told = true; });
        QTRY_COMPARE(display.held(), 1);
        client.release();
        display.giveBack();
        QTRY_COMPARE(display.calls, (QStringList { kYield, uR"(EndYield y1 {"resume":false})"_s }));
        QVERIFY(!told);
    }
};

QTEST_GUILESS_MAIN(TestDisplayClient)
#include "test_displayclient.moc"
