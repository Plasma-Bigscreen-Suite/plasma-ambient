#include "dbusinhibitions.h"
#include "fakepolicyagent.h"

#include <QtTest>

using namespace ambient;

class TestDBusInhibitions : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void absentServiceIsNotPresent()
    {
        bool present = true;
        QVERIFY(readActiveInhibitions(QDBusConnection::sessionBus(), &present).isEmpty());
        QVERIFY(!present);
    }

    void readsTheShellEntries()
    {
        test::FakePolicyAgent agent;
        agent.entries = {
            { QStringLiteral("sleep"), QStringLiteral("org.kde.plasmashell"),
                QStringLiteral("Plasma Bigscreen has enabled system-wide inhibition"),
                QStringLiteral("block"), 3 },
            { QStringLiteral("idle"), QStringLiteral("org.kde.plasmashell"),
                QStringLiteral("Plasma Bigscreen has enabled system-wide inhibition"),
                QStringLiteral("block"), 3 },
        };
        QVERIFY(agent.publish());
        bool present = false;
        const QList<Inhibition> read
            = readActiveInhibitions(QDBusConnection::sessionBus(), &present);
        agent.unpublish();
        QVERIFY(present);
        QCOMPARE(read.size(), 2);
        QCOMPARE(read[1].what, QStringLiteral("idle"));
        QCOMPARE(read[1].application, QStringLiteral("org.kde.plasmashell"));
        QCOMPARE(
            read[1].reason, QStringLiteral("Plasma Bigscreen has enabled system-wide inhibition"));
        QCOMPARE(read[1].mode, QStringLiteral("block"));
        QCOMPARE(read[1].flags, 3u);
        QVERIFY(!inhibitionsBlock(read, { QStringLiteral("org.kde.plasmashell") }));
        QVERIFY(inhibitionsBlock(read, { }));
    }

    void emptyListIsPresent()
    {
        test::FakePolicyAgent agent;
        QVERIFY(agent.publish());
        bool present = false;
        QVERIFY(readActiveInhibitions(QDBusConnection::sessionBus(), &present).isEmpty());
        agent.unpublish();
        QVERIFY(present);
    }

    void wrongTypeIsEmpty()
    {
        test::FakePolicyAgent agent;
        agent.replacement = QVariant::fromValue(QStringList { QStringLiteral("idle") });
        QVERIFY(agent.publish());
        bool present = false;
        QVERIFY(readActiveInhibitions(QDBusConnection::sessionBus(), &present).isEmpty());
        QVERIFY(present);
        // A single entry instead of an array arrives as a QDBusArgument of the wrong signature.
        agent.replacement = QVariant::fromValue(test::FakeInhibition { QStringLiteral("idle"),
            QStringLiteral("app"), QStringLiteral("why"), QStringLiteral("block"), 1 });
        present = false;
        QVERIFY(readActiveInhibitions(QDBusConnection::sessionBus(), &present).isEmpty());
        agent.unpublish();
        QVERIFY(present);
    }

    void plainValueIsEmpty() { QVERIFY(inhibitionsFromDBus(QVariant(42)).isEmpty()); }
};

QTEST_GUILESS_MAIN(TestDBusInhibitions)
#include "test_dbusinhibitions.moc"
