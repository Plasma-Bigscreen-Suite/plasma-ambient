#include "fakeidlesource.h"
#include "fakepolicyagent.h"
#include "idleprobe.h"
#include "waylandidlenotifier.h"

#include <QGuiApplication>
#include <QTimer>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

class TestIdleProbe : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void unavailableSourcesFail()
    {
        test::FakeIdleSource honour;
        test::FakeIdleSource inputOnly;
        inputOnly.isAvailable = false;
        QString text;
        QTextStream out(&text);
        QCOMPARE(probeIdle(1, out, honour, inputOnly, 0), 1);
        out.flush();
        QCOMPARE(text, u"probe-idle: the compositor offers no ext_idle_notifier_v1\n"_s);
    }

    void reportsEventsAndInhibitions()
    {
        test::FakePolicyAgent agent;
        agent.entries = { { u"idle"_s, u"org.kde.plasmashell"_s, u"shell"_s, u"block"_s, 3 },
            { u"idle"_s, u"org.example.Player"_s, u"video"_s, u"block"_s, 1 } };
        QVERIFY(agent.publish());
        test::FakeIdleSource honour;
        test::FakeIdleSource inputOnly;
        QTimer::singleShot(300, &honour, [&] { honour.setIdle(true); });
        QTimer::singleShot(400, &inputOnly, [&] { inputOnly.setIdle(true); });
        QTimer::singleShot(500, &honour, [&] { honour.setIdle(false); });
        QString text;
        QTextStream out(&text);
        QCOMPARE(probeIdle(1, out, honour, inputOnly, 1), 0);
        agent.unpublish();
        out.flush();
        QCOMPARE(honour.mode, IdleMode::HonourInhibitors);
        QCOMPARE(inputOnly.mode, IdleMode::InputOnly);
        QCOMPARE(honour.timeout, std::chrono::milliseconds(1000));
        const QStringList lines = text.split(u'\n');
        QCOMPARE(lines.value(0), u"ext_idle_notifier_v1: version 1"_s);
        QCOMPARE(lines.value(1), u"input_only: version 1, falls back to honouring inhibitors"_s);
        QCOMPARE(lines.value(2),
            u"inhibition: what=idle application=org.kde.plasmashell mode=block flags=3 "
            "reason=\"shell\" (ignored)"_s);
        QCOMPARE(lines.value(3),
            u"inhibition: what=idle application=org.example.Player mode=block flags=1 "
            "reason=\"video\""_s);
        QCOMPARE(lines.value(4), u"inhibitions: blocking=true"_s);
        QCOMPARE(lines.value(5), u"watching: timeout 1s, exiting at +3s"_s);
        QVERIFY(lines.value(6).startsWith(u"honour_inhibitors: idled at +0."_s));
        QVERIFY(lines.value(7).startsWith(u"input_only: idled at +0."_s));
        QVERIFY(lines.value(8).startsWith(u"honour_inhibitors: resumed at +0."_s));
        QCOMPARE(lines.value(11), u"inhibitions: blocking=true"_s);
        QCOMPARE(lines.value(12), u"probe-idle: done"_s);
    }

    void waylandNotifierIsUnavailableOffWayland()
    {
        WaylandIdleNotifier notifier;
        QVERIFY(!notifier.available());
        QCOMPARE(notifier.boundVersion(), 0);
        notifier.watch(std::chrono::seconds(5), IdleMode::InputOnly);
        QVERIFY(!notifier.idle());
    }
};

QTEST_MAIN(TestIdleProbe)
#include "test_idleprobe.moc"
