// The service's side of updates against a fake systemd and logind on a private bus.
#include "fakesystemd.h"
#include "stubhome.h"
#include "updates.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace fake;
using namespace Qt::StringLiterals;

namespace {

const QString kService = u"StartUnit plasma-ambient-update.service"_s;

} // namespace

class TestUpdates : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<FakeSystemd> m_systemd;
    std::unique_ptr<FakeLogind> m_logind;

    std::unique_ptr<Updates> make()
    {
        auto updates = std::make_unique<Updates>(QDBusConnection::sessionBus(),
            QDBusConnection::sessionBus(), m_dir->path(), u"0.2.0"_s);
        [&] { QTRY_COMPARE(updates->state(), Updates::State::On); }();
        return updates;
    }
    void stage(const QString &tag)
    {
        writeFile(m_dir->path() + u"/update-state.json"_s,
            updateRecordToJson(
                { u"2026-12-06T04:51:00Z"_s, u"staged"_s, tag, QString::fromLatin1(kWaitReason) }));
    }

private Q_SLOTS:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_systemd = std::make_unique<FakeSystemd>();
        QVERIFY(m_systemd->publish());
        m_logind = std::make_unique<FakeLogind>();
        QVERIFY(m_logind->publish());
    }

    void cleanup()
    {
        m_logind.reset();
        m_systemd.reset();
        m_dir.reset();
    }

    void stateFollowsSystemd()
    {
        auto updates = make();
        QCOMPARE(m_systemd->calls.first(), u"GetUnitFileState plasma-ambient-update.timer"_s);
        QSignalSpy changed(updates.get(), &Updates::stateChanged);
        m_systemd->timerState = u"disabled"_s;
        updates->refresh();
        QTRY_COMPARE(updates->state(), Updates::State::Off);
        m_systemd->timerState.clear();
        updates->refresh();
        QTRY_COMPARE(updates->state(), Updates::State::Missing);
        updates->refresh(); // the same again: no signal
        QTest::qWait(50);
        QCOMPARE(changed.size(), 2);
        QCOMPARE(updates->installed(), u"0.2.0"_s);
    }

    void timerIsTurnedOffAndOn()
    {
        auto updates = make();
        m_systemd->calls.clear();
        bool answer = false;
        updates->setEnabled(false, [&](bool ok) { answer = ok; });
        QTRY_COMPARE(updates->state(), Updates::State::Off);
        QVERIFY(answer);
        QCOMPARE(m_systemd->calls.mid(0, 3),
            (QStringList { u"StopUnit plasma-ambient-update.timer"_s,
                u"DisableUnitFiles plasma-ambient-update.timer"_s, u"Reload "_s }));
        m_systemd->calls.clear();
        updates->setEnabled(true, [&](bool ok) { answer = !ok; });
        QTRY_COMPARE(updates->state(), Updates::State::On);
        QVERIFY(!answer);
        QCOMPARE(m_systemd->calls.mid(0, 3),
            (QStringList { u"EnableUnitFiles plasma-ambient-update.timer"_s, u"Reload "_s,
                u"StartUnit plasma-ambient-update.timer"_s }));
        // systemd refuses.
        int refused = 0;
        m_systemd->refuse = { u"EnableUnitFiles"_s, u"DisableUnitFiles"_s };
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"systemd refused"_s));
        updates->setEnabled(true, [&](bool ok) { refused += ok ? 0 : 1; });
        QTRY_COMPARE(refused, 1);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"systemd refused"_s));
        updates->setEnabled(false, [&](bool ok) { refused += ok ? 0 : 1; });
        QTRY_COMPARE(refused, 2);
    }

    void updateNowStartsTheUnit()
    {
        auto updates = make();
        bool answer = false;
        updates->updateNow([&](bool ok) { answer = ok; });
        QTRY_VERIFY(answer);
        QCOMPARE(m_systemd->started(), QStringList { kService });
    }

    void recordAndWaiting()
    {
        auto updates = make();
        QCOMPARE(updates->record(), UpdateRecord());
        QCOMPARE(updates->waiting(), QString());
        stage(u"v0.3.0"_s);
        QCOMPARE(updates->record().result, u"staged"_s);
        QCOMPARE(updates->waiting(), u"v0.3.0"_s);
        writeFile(m_dir->path() + u"/update.json"_s, R"({"bad":["v0.3.0"]})");
        QCOMPARE(updates->waiting(), QString());
    }

    void wakeSwitchesAWaitingRelease()
    {
        auto updates = make();
        QSignalSpy started(updates.get(), &Updates::started);
        m_systemd->calls.clear();
        // Nothing waits: a wake changes nothing.
        m_logind->prepareForSleep(false);
        QTest::qWait(100);
        QCOMPARE(m_systemd->calls, QStringList());
        stage(u"v0.3.0"_s);
        m_logind->prepareForSleep(true); // going to sleep
        QTest::qWait(100);
        QCOMPARE(m_systemd->calls, QStringList());
        m_logind->prepareForSleep(false);
        QTRY_COMPARE(started.size(), 1);
        QCOMPARE(started.first().first().toString(), u"the computer woke up"_s);
        QCOMPARE(m_systemd->started(), QStringList { kService });
        // The timer off turns it off.
        m_systemd->timerState = u"disabled"_s;
        m_logind->prepareForSleep(false);
        QTRY_COMPARE(updates->state(), Updates::State::Off);
        QTest::qWait(50);
        QCOMPARE(m_systemd->started().size(), 1);
        // systemd refuses to start it.
        m_systemd->timerState = u"enabled"_s;
        m_systemd->refuse = { u"StartUnit"_s };
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"systemd refused"_s));
        m_logind->prepareForSleep(false);
        QTRY_COMPARE(m_systemd->started().size(), 2);
        QTest::qWait(50);
        QCOMPARE(started.size(), 1);
    }

    void endOfARequestedSessionSwitchesAWaitingRelease()
    {
        auto updates = make();
        QSignalSpy started(updates.get(), &Updates::started);
        stage(u"v0.3.0"_s);
        // A session Ambient started by itself never blocked the updater.
        updates->sessionChanged(Session::Idle);
        updates->sessionChanged(Session::None);
        updates->sessionChanged(Session::Manual);
        updates->sessionChanged(Session::Manual);
        QTest::qWait(100);
        QCOMPARE(started.size(), 0);
        updates->sessionChanged(Session::None);
        QTRY_COMPARE(started.size(), 1);
        QCOMPARE(started.first().first().toString(), u"nothing asked for is showing any more"_s);
        // At most once in ten minutes.
        updates->sessionChanged(Session::Manual);
        updates->sessionChanged(Session::Idle);
        QTest::qWait(100);
        QCOMPARE(started.size(), 1);
        updates->setRetryGapMs(0);
        updates->sessionChanged(Session::Manual);
        updates->sessionChanged(Session::None);
        QTRY_COMPARE(started.size(), 2);
        // Nothing waits: nothing is started.
        QVERIFY(QFile::remove(m_dir->path() + u"/update-state.json"_s));
        updates->sessionChanged(Session::Manual);
        updates->sessionChanged(Session::None);
        QTest::qWait(100);
        QCOMPARE(started.size(), 2);
    }

    void withoutASystemBus()
    {
        Updates updates(
            QDBusConnection::sessionBus(), QDBusConnection(QString()), m_dir->path(), u"0.2.0"_s);
        QTRY_COMPARE(updates.state(), Updates::State::On);
    }

    void defaultDataDir() { QVERIFY(Updates::defaultDataDir().endsWith(u"/plasma-ambient"_s)); }
};

QTEST_GUILESS_MAIN(TestUpdates)
#include "test_updates.moc"
