#include "fakecomponent.h"
#include "peerwatcher.h"

#include <QSignalSpy>
#include <QtTest>

using namespace ambient;

namespace {

const QString kGlance = QStringLiteral("org.bigscreen.Glance");

} // namespace

class TestPeerWatcher : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void absentIsIdle()
    {
        PeerWatcher watcher(kGlance, QDBusConnection::sessionBus());
        QSignalSpy changed(&watcher, &PeerWatcher::stateChanged);
        QTest::qWait(100);
        QCOMPARE(watcher.state(), QStringLiteral("idle"));
        QCOMPARE(changed.size(), 0);
    }

    void followsState()
    {
        fake::FakeComponent glance(kGlance);
        glance.state = QStringLiteral("interactive");
        QVERIFY(glance.publish());
        PeerWatcher watcher(kGlance, QDBusConnection::sessionBus());
        QTRY_COMPARE(watcher.state(), QStringLiteral("interactive"));
        QSignalSpy changed(&watcher, &PeerWatcher::stateChanged);
        glance.setState(QStringLiteral("fullscreen"));
        QTRY_COMPARE(watcher.state(), QStringLiteral("fullscreen"));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(changed.first().first().toString(), QStringLiteral("fullscreen"));
        // Another property, or the same property of another interface, changes nothing.
        glance.announceOther();
        glance.announceOtherInterface(QStringLiteral("busy"));
        glance.setState(QStringLiteral("fullscreen"));
        QTest::qWait(100);
        QCOMPARE(changed.size(), 1);
        // An empty state reads as idle.
        glance.setState(QString());
        QTRY_COMPARE(watcher.state(), QStringLiteral("idle"));
    }

    void vanishedPeerIsIdleAgain()
    {
        fake::FakeComponent glance(kGlance);
        glance.state = QStringLiteral("interactive");
        QVERIFY(glance.publish());
        PeerWatcher watcher(kGlance, QDBusConnection::sessionBus());
        QTRY_COMPARE(watcher.state(), QStringLiteral("interactive"));
        glance.unpublish();
        QTRY_COMPARE(watcher.state(), QStringLiteral("idle"));
        QVERIFY(glance.publish());
        QTRY_COMPARE(watcher.state(), QStringLiteral("interactive"));
    }
};

QTEST_GUILESS_MAIN(TestPeerWatcher)
#include "test_peerwatcher.moc"
