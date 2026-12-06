#include "fakescreensaver.h"
#include "lockwatcher.h"

#include <QSignalSpy>
#include <QtTest>

using namespace ambient;

class TestLockWatcher : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void absentMeansUnlocked()
    {
        LockWatcher watcher(QDBusConnection::sessionBus());
        QSignalSpy changed(&watcher, &LockWatcher::lockedChanged);
        QTest::qWait(100);
        QVERIFY(!watcher.locked());
        QCOMPARE(changed.size(), 0);
    }

    void readsInitialState()
    {
        fake::FakeScreenSaver saver;
        saver.active = true;
        QVERIFY(saver.publish());
        LockWatcher watcher(QDBusConnection::sessionBus());
        QTRY_VERIFY(watcher.locked());
    }

    void followsActiveChanged()
    {
        fake::FakeScreenSaver saver;
        QVERIFY(saver.publish());
        LockWatcher watcher(QDBusConnection::sessionBus());
        QSignalSpy changed(&watcher, &LockWatcher::lockedChanged);
        QTest::qWait(100);
        saver.setActive(true);
        QTRY_COMPARE(changed.size(), 1);
        QVERIFY(watcher.locked());
        QCOMPARE(changed.first().first().toBool(), true);
        saver.setActive(false);
        QTRY_COMPARE(changed.size(), 2);
        QVERIFY(!watcher.locked());
    }

    void serviceRestartIsReRead()
    {
        fake::FakeScreenSaver saver;
        saver.active = true;
        QVERIFY(saver.publish());
        LockWatcher watcher(QDBusConnection::sessionBus());
        QTRY_VERIFY(watcher.locked());
        // Gone: unlocked. Back and locked: read again.
        saver.unpublish();
        QTRY_VERIFY(!watcher.locked());
        QVERIFY(saver.publish());
        QTRY_VERIFY(watcher.locked());
    }
};

QTEST_GUILESS_MAIN(TestLockWatcher)
#include "test_lockwatcher.moc"
