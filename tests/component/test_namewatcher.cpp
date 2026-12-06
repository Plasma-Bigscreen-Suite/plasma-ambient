#include "namewatcher.h"

#include <QDBusConnectionInterface>
#include <QSignalSpy>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

class TestNameWatcher : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void followsTheOwnerOfTheName()
    {
        const QString name = QString::fromLatin1(kBridgeService);
        NameWatcher watcher(name, QDBusConnection::sessionBus());
        QVERIFY(!watcher.present());
        QSignalSpy changed(&watcher, &NameWatcher::presentChanged);
        QDBusConnection other
            = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"bridge"_s);
        QVERIFY(other.registerService(name));
        QTRY_VERIFY(watcher.present());
        QCOMPARE(changed.size(), 1);
        // A watcher made while the name is owned starts present.
        NameWatcher late(name, QDBusConnection::sessionBus());
        QVERIFY(late.present());
        QVERIFY(other.unregisterService(name));
        QTRY_VERIFY(!watcher.present());
        QCOMPARE(changed.size(), 2);
        QCOMPARE(changed.last().first().toBool(), false);
        QDBusConnection::disconnectFromBus(u"bridge"_s);
    }
};

QTEST_GUILESS_MAIN(TestNameWatcher)
#include "test_namewatcher.moc"
