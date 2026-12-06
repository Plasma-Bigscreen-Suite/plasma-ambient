#include "fakepolicyagent.h"
#include "inhibitionwatcher.h"

#include <QSignalSpy>
#include <QtTest>

using namespace ambient;

namespace {

const QString kShell = QStringLiteral("org.kde.plasmashell");
const QString kReason = QStringLiteral("Plasma Bigscreen has enabled system-wide inhibition");

// The television's value (plan D5).
QList<fake::FakeInhibition> televisionEntries()
{
    return { { QStringLiteral("sleep"), kShell, kReason, QStringLiteral("block"), 3 },
        { QStringLiteral("idle"), kShell, kReason, QStringLiteral("block"), 3 } };
}

fake::FakeInhibition videoEntry()
{
    return { QStringLiteral("idle"), QStringLiteral("org.example.Player"),
        QStringLiteral("playing"), QStringLiteral("block"), 0 };
}

QDBusConnection agentBus()
{
    return QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("agent"));
}

} // namespace

class TestInhibitionWatcher : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void cleanup() { QDBusConnection::disconnectFromBus(QStringLiteral("agent")); }

    void absentMeansNone()
    {
        InhibitionWatcher watcher(QDBusConnection::sessionBus());
        QTest::qWait(100);
        QVERIFY(!watcher.inhibited());
        QVERIFY(watcher.entries().isEmpty());
    }

    void ignoresShellAndSleepEntries()
    {
        fake::FakePolicyAgent agent;
        agent.entries = televisionEntries();
        QVERIFY(agent.publish(agentBus()));
        InhibitionWatcher watcher(QDBusConnection::sessionBus());
        watcher.setIgnored({ kShell });
        QTRY_COMPARE(watcher.entries().size(), 2);
        QVERIFY(!watcher.inhibited());
        // Not ignored, the shell's idle entry blocks; its sleep entry never does.
        QSignalSpy changed(&watcher, &InhibitionWatcher::inhibitedChanged);
        watcher.setIgnored({ });
        QVERIFY(watcher.inhibited());
        QCOMPARE(changed.size(), 1);
    }

    void blockingEntryBlocks()
    {
        fake::FakePolicyAgent agent;
        agent.entries = televisionEntries() << videoEntry();
        QVERIFY(agent.publish(agentBus()));
        InhibitionWatcher watcher(QDBusConnection::sessionBus());
        watcher.setIgnored({ kShell });
        QTRY_VERIFY(watcher.inhibited());
    }

    void followsPropertiesChanged()
    {
        fake::FakePolicyAgent agent;
        agent.entries = televisionEntries();
        QVERIFY(agent.publish(agentBus()));
        InhibitionWatcher watcher(QDBusConnection::sessionBus());
        watcher.setIgnored({ kShell });
        QTRY_COMPARE(watcher.entries().size(), 2);
        agent.announce(televisionEntries() << videoEntry());
        QTRY_VERIFY(watcher.inhibited());
        // Only invalidated: the watcher reads the property again.
        agent.announce(televisionEntries(), true);
        QTRY_VERIFY(!watcher.inhibited());
        // Gone: nothing inhibits.
        agent.announce(televisionEntries() << videoEntry());
        QTRY_VERIFY(watcher.inhibited());
        agent.unpublish(agentBus());
        QTRY_VERIFY(!watcher.inhibited());
        QVERIFY(watcher.entries().isEmpty());
    }

    void otherPropertiesAndShortSignalsAreIgnored()
    {
        fake::FakePolicyAgent agent;
        agent.entries = { videoEntry() };
        QVERIFY(agent.publish(agentBus()));
        InhibitionWatcher watcher(QDBusConnection::sessionBus());
        QTRY_VERIFY(watcher.inhibited());
        const int reads = agent.reads;
        QDBusMessage other = QDBusMessage::createSignal(
            QStringLiteral("/org/kde/Solid/PowerManagement/PolicyAgent"),
            QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
        other << QStringLiteral("org.kde.Solid.PowerManagement.PolicyAgent")
              << QVariantMap { { QStringLiteral("Other"), 1 } } << QStringList();
        agentBus().send(other);
        QDBusMessage shortSignal = QDBusMessage::createSignal(
            QStringLiteral("/org/kde/Solid/PowerManagement/PolicyAgent"),
            QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
        shortSignal << QStringLiteral("org.kde.Solid.PowerManagement.PolicyAgent");
        agentBus().send(shortSignal);
        QTest::qWait(100);
        QVERIFY(watcher.inhibited());
        QCOMPARE(agent.reads, reads);
    }
};

QTEST_GUILESS_MAIN(TestInhibitionWatcher)
#include "test_inhibitionwatcher.moc"
