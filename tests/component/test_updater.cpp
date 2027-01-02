// plasma-ambient update against a fake GitHub (FakeHttp), stub get.sh and install.sh in a
// temporary data directory, and FakeAmbient on a private bus.
#include "fakeambient.h"
#include "fakehttp.h"
#include "stubhome.h"
#include "updater.h"
#include "updaterecord.h"

#include <QDateTime>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace fake;
using namespace Qt::StringLiterals;

namespace {

// Stages $PLASMA_AMBIENT_VERSION beside the others, as get.sh --stage-only does.
const QByteArray kGetSh = R"sh(#!/bin/sh
echo "get.sh $* version=$PLASMA_AMBIENT_VERSION releases=$PLASMA_AMBIENT_RELEASES" >>"$STUB_LOG"
[ -z "$STUB_GET_SLEEP" ] || sleep "$STUB_GET_SLEEP"
[ -z "$STUB_GET_FAIL" ] || exit 1
[ -z "$STUB_GET_REPORT" ] || { echo "$STUB_GET_REPORT" >"$PLASMA_AMBIENT_REPORT"; exit 1; }
here=$(dirname "$0")
release=$STUB_DATA/releases/${PLASMA_AMBIENT_VERSION#v}
mkdir -p "$release/bin" "$release/share/plasma-ambient"
cp "$here/get.sh" "$here/install.sh" "$release/share/plasma-ambient/"
cp "$here/../../bin/plasma-ambient-service" "$release/bin/"
[ -z "$STUB_GET_BUILT" ] || echo "$STUB_GET_BUILT" >"$release/share/plasma-ambient/BUILT_HERE"
echo "staged"
)sh";

// install.sh --activate V switches current, unless V is listed in $STUB_ACTIVATE_FAIL.
const QByteArray kInstallSh = R"sh(#!/bin/sh
owner=$(basename "$(dirname "$(dirname "$(dirname "$0")")")")
echo "install.sh($owner) $*" >>"$STUB_LOG"
[ "$1" = --activate ] || exit 2
case " $STUB_ACTIVATE_FAIL " in *" $2 "*) exit 1 ;; esac
ln -sfn "$STUB_DATA/releases/$2" "$STUB_DATA/current"
)sh";

} // namespace

class TestUpdater : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<FakeHttp> m_github;
    std::unique_ptr<FakeAmbient> m_ambient;
    UpdaterConfig m_config;

    QString data() const { return m_dir->path() + u"/data"_s; }
    QString logPath() const { return m_dir->path() + u"/stub.log"_s; }
    QStringList log() const
    {
        return QString::fromUtf8(readFile(logPath())).split(u'\n', Qt::SkipEmptyParts);
    }
    QString current() const { return QFileInfo(data() + u"/current"_s).symLinkTarget(); }
    QString release(const QString &version) const { return data() + u"/releases/"_s + version; }
    bool staged(const QString &version) const
    {
        return QFileInfo(release(version) + u"/bin/plasma-ambient-service"_s).isExecutable();
    }

    void install(const QString &version)
    {
        const QString dir = release(version);
        writeFile(dir + u"/bin/plasma-ambient-service"_s, "#!/bin/sh\n", true);
        writeFile(dir + u"/share/plasma-ambient/get.sh"_s, kGetSh, true);
        writeFile(dir + u"/share/plasma-ambient/install.sh"_s, kInstallSh, true);
        QFile::remove(data() + u"/current"_s);
        QVERIFY(QFile::link(dir, data() + u"/current"_s));
    }

    // GitHub's releases/latest redirect.
    void latest(const QString &tag)
    {
        m_github->route(u"/releases/latest"_s,
            { 302, { },
                { qMakePair("Location"_ba,
                    m_github->origin().toUtf8() + "/releases/tag/" + tag.toUtf8()) } });
    }

    // What the service's get_state answers.
    void answers(const QString &version, bool ready = true)
    {
        m_ambient->answer = { { u"ok"_s, true },
            { u"result"_s, QJsonObject { { u"version"_s, version }, { u"ready"_s, ready } } } };
    }

    struct Result {
        int code = -1;
        QString out;
        QString err;
    };

    Result update()
    {
        Result result;
        QTextStream out(&result.out);
        QTextStream err(&result.err);
        result.code = runUpdate(m_config, QDBusConnection::sessionBus(), out, err);
        out.flush();
        err.flush();
        return result;
    }

    UpdateRecord record() const
    {
        return parseUpdateRecord(readFile(data() + u"/update-state.json"_s));
    }

    QStringList badTags() const
    {
        QStringList tags;
        const QJsonArray bad = QJsonDocument::fromJson(readFile(data() + u"/update.json"_s))
                                   .object()[u"bad"_s]
                                   .toArray();
        for (const QJsonValue &tag : bad)
            tags.append(tag.toString());
        return tags;
    }

private Q_SLOTS:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_github = std::make_unique<FakeHttp>();
        m_ambient = std::make_unique<FakeAmbient>();
        QVERIFY(m_ambient->publish());
        m_config = UpdaterConfig();
        m_config.releases = m_github->url(u"/releases"_s);
        m_config.dataDir = data();
        m_config.runningVersion = u"0.2.0"_s;
        m_config.healthTimeoutMs = 300;
        m_config.healthPollMs = 50;
        m_config.environment = QProcessEnvironment::systemEnvironment();
        m_config.environment.insert(u"STUB_LOG"_s, logPath());
        m_config.environment.insert(u"STUB_DATA"_s, data());
        writeFile(logPath(), { });
        install(u"0.2.0"_s);
    }

    void cleanup()
    {
        m_ambient.reset();
        m_github.reset();
        m_dir.reset();
    }

    void upToDateDoesNothing()
    {
        latest(u"v0.2.0"_s);
        const Result result = update();
        QCOMPARE(result.code, 0);
        QCOMPARE(result.out, u"Plasma Ambient 0.2.0 is up to date.\n"_s);
        QCOMPARE(m_github->requests.size(), 1);
        QCOMPARE(m_github->requests[0].method, "HEAD"_ba);
        QCOMPARE(m_github->requests[0].headers.value("user-agent"), "plasma-ambient/0.2.0"_ba);
        QCOMPARE(log(), QStringList());
        QCOMPARE(m_ambient->stateReads, 0);
        // The run is written down for the settings window.
        const UpdateRecord done = record();
        QCOMPARE(done.result, u"Up to date (latest: v0.2.0)"_s);
        QVERIFY(
            QDateTime::fromString(done.checked, Qt::ISODate).secsTo(QDateTime::currentDateTimeUtc())
            < 60);
        QCOMPARE(done.staged, QString());
    }

    void neverDowngrades()
    {
        latest(u"v0.1.9"_s);
        const Result result = update();
        QCOMPARE(result.code, 0);
        QVERIFY(result.out.contains(u"is up to date"_s));
        QCOMPARE(log(), QStringList());
        QCOMPARE(current(), release(u"0.2.0"_s));
    }

    void malformedTagIsRefused()
    {
        for (const QString &tag : { u"latest-build"_s, u"v0.3"_s, u"0.3.0"_s, u"v0.3.0-rc1"_s }) {
            latest(tag);
            const Result result = update();
            QCOMPARE(result.code, 1);
            QCOMPARE(result.err,
                u"plasma-ambient: cannot find the latest release: the latest release has no version tag\n"_s);
        }
        QCOMPARE(log(), QStringList());
    }

    void offlineExitsOneAndTouchesNothing()
    {
        const QByteArray before = treeHash(m_dir->path());
        m_github->route(u"/releases/latest"_s, { .drop = true });
        Result result = update();
        QCOMPARE(result.code, 1);
        QVERIFY(result.err.contains(u"no answer; is this computer online?"_s));
        // No release yet: GitHub answers 404; and a page that does not redirect.
        m_github->route(u"/releases/latest"_s, { 404, "not found" });
        result = update();
        QCOMPARE(result.code, 1);
        QVERIFY(result.err.contains(u"the release page answered 404"_s));
        m_github->route(u"/releases/latest"_s, { 200, { } });
        QCOMPARE(update().code, 1);
        // Only the record of the run is written.
        QCOMPARE(
            record().result, u"Could not find the latest release: the release page answered 200"_s);
        QVERIFY(QFile::remove(data() + u"/update-state.json"_s));
        QCOMPARE(treeHash(m_dir->path()), before);
        QCOMPARE(m_ambient->stateReads, 0);
    }

    void stagesThenSwitchesWhenIdle()
    {
        latest(u"v0.3.0"_s);
        answers(u"0.3.0"_s);
        const Result result = update();
        QCOMPARE(result.code, 0);
        QVERIFY(result.out.contains(u"staged\n"_s));
        QVERIFY(result.out.endsWith(u"Plasma Ambient is updated to 0.3.0.\n"_s));
        QCOMPARE(log(),
            (QStringList {
                u"get.sh --stage-only version=v0.3.0 releases="_s + m_config.releases.toString(),
                u"install.sh(0.3.0) --activate 0.3.0"_s }));
        QCOMPARE(current(), release(u"0.3.0"_s));
        QCOMPARE(m_ambient->requests.size(), 1);
        QCOMPARE(m_ambient->requests[0][u"command"_s].toString(), u"get_state"_s);
        QVERIFY(m_ambient->requests[0][u"id"_s].toString().startsWith(u"update-"_s));
        QCOMPARE(record().result, u"Updated to v0.3.0"_s);
        QCOMPARE(record().staged, QString());
    }

    void showingByIdleDoesNotBlock()
    {
        // The screensaver Ambient started because the television was idle (it is, at night).
        latest(u"v0.3.0"_s);
        answers(u"0.3.0"_s);
        m_ambient->state = u"active"_s;
        m_ambient->startedBy = u"idle"_s;
        QCOMPARE(update().code, 0);
        QCOMPARE(current(), release(u"0.3.0"_s));
    }

    void showingOnRequestBlocks()
    {
        latest(u"v0.3.0"_s);
        m_ambient->state = u"active"_s;
        m_ambient->startedBy = u"request"_s;
        QCOMPARE(update().code, 0);
        QCOMPARE(current(), release(u"0.2.0"_s));
        QCOMPARE(record(),
            (UpdateRecord { record().checked,
                u"v0.3.0 is staged, waiting until nothing is showing"_s, u"v0.3.0"_s,
                u"waiting until nothing is showing"_s }));
        // An older service that does not say who started it blocks too.
        m_ambient->startedBy.clear();
        QCOMPARE(update().code, 0);
        QCOMPARE(current(), release(u"0.2.0"_s));
    }

    void waitingReleaseIsSwitchedWithoutTheNetwork()
    {
        latest(u"v0.3.0"_s);
        answers(u"0.3.0"_s);
        m_ambient->state = u"active"_s;
        QCOMPARE(update().code, 0);
        QCOMPARE(record().staged, u"v0.3.0"_s);
        // Started again after a wake: GitHub cannot be reached yet.
        m_github->route(u"/releases/latest"_s, { .drop = true });
        m_github->requests.clear();
        m_ambient->state = u"idle"_s;
        const Result result = update();
        QCOMPARE(result.code, 0);
        QVERIFY(result.out.startsWith(u"Plasma Ambient 0.3.0 is staged; switching to it.\n"_s));
        QCOMPARE(m_github->requests.size(), 0);
        QCOMPARE(current(), release(u"0.3.0"_s));
        QCOMPARE(record().staged, QString());
        QCOMPARE(record().reason, QString());
    }

    void waitingReleaseWhoseFilesAreGoneIsLookedForAgain()
    {
        writeFile(data() + u"/update-state.json"_s,
            updateRecordToJson({ { }, { }, u"v0.3.0"_s, u"waiting"_s }));
        latest(u"v0.2.0"_s);
        QCOMPARE(update().code, 0);
        QCOMPARE(m_github->requests.size(), 1);
        QCOMPARE(record().staged, QString());
        QCOMPARE(record().reason, QString());
    }

    void recordThatCannotBeWrittenIsSaid()
    {
        QVERIFY(QDir().mkpath(data() + u"/update-state.json"_s));
        latest(u"v0.2.0"_s);
        const Result result = update();
        QCOMPARE(result.code, 0);
        QVERIFY(result.err.contains(u"plasma-ambient: could not write "_s));
    }

    void activeLeavesItStaged()
    {
        latest(u"v0.3.0"_s);
        m_ambient->state = u"running"_s;
        const Result result = update();
        QCOMPARE(result.code, 0);
        QVERIFY(result.out.endsWith(
            u"Plasma Ambient 0.3.0 is ready; it will switch when Ambient is idle.\n"_s));
        QVERIFY(staged(u"0.3.0"_s));
        QCOMPARE(current(), release(u"0.2.0"_s));
        QCOMPARE(log().size(), 1);
        // A service that refuses to say counts as not idle.
        m_ambient->state.clear();
        QCOMPARE(update().code, 0);
        QCOMPARE(current(), release(u"0.2.0"_s));
        QCOMPARE(log().size(), 1);
    }

    void stagedIsSwitchedOnTheNextRunWithoutDownloading()
    {
        latest(u"v0.3.0"_s);
        answers(u"0.3.0"_s);
        m_ambient->state = u"running"_s;
        QCOMPARE(update().code, 0);
        m_ambient->state = u"idle"_s;
        QCOMPARE(update().code, 0);
        QCOMPARE(current(), release(u"0.3.0"_s));
        QCOMPARE(log().filter(u"get.sh"_s).size(), 1);
        QCOMPARE(log().filter(u"install.sh(0.3.0) --activate 0.3.0"_s).size(), 1);
    }

    void stagingFailureExitsOne()
    {
        latest(u"v0.3.0"_s);
        m_config.environment.insert(u"STUB_GET_FAIL"_s, u"1"_s);
        Result result = update();
        QCOMPARE(result.code, 1);
        QCOMPARE(result.err,
            u"plasma-ambient: Plasma Ambient 0.3.0 could not be downloaded; nothing was switched.\n"_s);
        QCOMPARE(record().result, u"v0.3.0 could not be downloaded"_s);
        QVERIFY(!staged(u"0.3.0"_s));
        QCOMPARE(current(), release(u"0.2.0"_s));
        QCOMPARE(m_ambient->stateReads, 0);
        // get.sh that does not finish in time is stopped.
        m_config.environment.remove(u"STUB_GET_FAIL"_s);
        m_config.environment.insert(u"STUB_GET_SLEEP"_s, u"10"_s);
        m_config.scriptTimeoutMs = 300;
        result = update();
        QCOMPARE(result.code, 1);
        QVERIFY(!staged(u"0.3.0"_s));
        // No shell at all.
        m_config.shell = m_dir->path() + u"/no-shell"_s;
        QCOMPARE(update().code, 1);
        QCOMPARE(current(), release(u"0.2.0"_s));
    }

    void healthCheckFailureRollsBackAndRemembers()
    {
        latest(u"v0.3.0"_s);
        answers(u"0.2.0"_s); // the old service still answers
        Result result = update();
        QCOMPARE(result.code, 1);
        QCOMPARE(result.err,
            u"plasma-ambient: Plasma Ambient 0.3.0 did not start; going back to 0.2.0.\n"_s);
        QCOMPARE(current(), release(u"0.2.0"_s));
        QCOMPARE(log().mid(1),
            (QStringList { u"install.sh(0.3.0) --activate 0.3.0"_s,
                u"install.sh(0.2.0) --activate 0.2.0"_s }));
        QVERIFY(m_ambient->requests.size() > 2); // polled until the deadline
        QCOMPARE(badTags(), QStringList { u"v0.3.0"_s });
        QCOMPARE(record().result, u"v0.3.0 did not start; back to 0.2.0"_s);
        // The next run does not try it again.
        result = update();
        QCOMPARE(result.code, 0);
        QVERIFY(result.out.contains(u"0.2.0 is up to date"_s));
        QCOMPARE(log().size(), 3);
    }

    void healthCheckNeedsReady()
    {
        latest(u"v0.3.0"_s);
        answers(u"0.3.0"_s, false);
        QCOMPARE(update().code, 1);
        QCOMPARE(current(), release(u"0.2.0"_s));
        // An error reply is not healthy either.
        writeFile(data() + u"/update.json"_s, { });
        m_ambient->answer = { { u"ok"_s, false } };
        QCOMPARE(update().code, 1);
        QCOMPARE(current(), release(u"0.2.0"_s));
    }

    void activationFailureRollsBack()
    {
        latest(u"v0.3.0"_s);
        answers(u"0.3.0"_s);
        m_config.environment.insert(u"STUB_ACTIVATE_FAIL"_s, u"0.3.0"_s);
        Result result = update();
        QCOMPARE(result.code, 1);
        QCOMPARE(m_ambient->requests.size(), 0); // no health check after a failed switch
        QCOMPARE(log().last(), u"install.sh(0.2.0) --activate 0.2.0"_s);
        QCOMPARE(badTags(), QStringList { u"v0.3.0"_s });
        // Going back fails too, and update.json cannot be written.
        latest(u"v0.4.0"_s);
        m_config.environment.insert(u"STUB_ACTIVATE_FAIL"_s, u"0.4.0 0.2.0"_s);
        QFile::remove(data() + u"/update.json"_s);
        QVERIFY(QDir().mkpath(data() + u"/update.json"_s));
        result = update();
        QCOMPARE(result.code, 1);
        QVERIFY(result.err.contains(
            u"plasma-ambient: going back failed too; run get.sh again to repair the install.\n"_s));
        QVERIFY(result.err.contains(u"plasma-ambient: could not remember that v0.4.0 failed\n"_s));
    }

    void badVersionIsSkippedButNewerIsTried()
    {
        writeFile(data() + u"/update.json"_s, R"({"bad": ["v0.3.0"]})");
        latest(u"v0.3.0"_s);
        QCOMPARE(update().code, 0);
        QCOMPARE(log(), QStringList());
        latest(u"v0.4.0"_s);
        answers(u"0.4.0"_s);
        QCOMPARE(update().code, 0);
        QCOMPARE(current(), release(u"0.4.0"_s));
        QCOMPARE(badTags(), QStringList { u"v0.3.0"_s });
    }

    void theSuiteSaysWhetherTheReleaseRunsYet()
    {
        // Without systemd the installer left services.json, and restarted through the suite.
        writeFile(data() + u"/services.json"_s, "{}");
        m_config.suite = m_dir->path() + u"/bigscreen-suite"_s;
        const auto suite = [this](const QByteArray &active) {
            writeFile(m_config.suite,
                "#!/bin/sh\necho \"suite $*\" >>\"$STUB_LOG\"\n"
                "echo '{\"load\": \"loaded\", \"active\": \""
                    + active + "\"}'\n",
                true);
        };
        // Nobody is logged in: nothing can answer, and nothing is wrong.
        latest(u"v0.3.0"_s);
        answers(u"0.2.0"_s);
        suite("waiting");
        Result result = update();
        QCOMPARE(result.code, 0);
        QVERIFY(result.out.endsWith(
            u"Plasma Ambient is updated to 0.3.0; it starts at the next login.\n"_s));
        QCOMPARE(record().result, u"Updated to v0.3.0; it starts at the next login"_s);
        QCOMPARE(log().last(), u"suite service status plasma-ambient.service --json"_s);
        QCOMPARE(m_ambient->requests.size(), 0);
        QCOMPARE(badTags(), QStringList());
        // It runs, so it has to answer; when it does not, the release before comes back.
        latest(u"v0.4.0"_s);
        suite("active");
        result = update();
        QCOMPARE(result.code, 1);
        QCOMPARE(current(), release(u"0.3.0"_s));
        QCOMPARE(badTags(), QStringList { u"v0.4.0"_s });
        latest(u"v0.5.0"_s);
        answers(u"0.5.0"_s);
        QCOMPARE(update().code, 0);
        QCOMPARE(record().result, u"Updated to v0.5.0"_s);
    }

    void withoutServicesTheReleaseWaitsForItsNextStart()
    {
        // The installer wrote down that nobody runs it, and there is no suite: the person starts
        // it.
        writeFile(data() + u"/services.json"_s, R"({"backend": "none"})");
        m_config.suite = m_dir->path() + u"/bigscreen-suite"_s;
        latest(u"v0.3.0"_s);
        answers(u"0.2.0"_s);
        QCOMPARE(update().code, 0);
        QCOMPARE(record().result, u"Updated to v0.3.0; it runs when Ambient is started again"_s);
        QCOMPARE(current(), release(u"0.3.0"_s));
        // A suite that came later and does not know it.
        writeFile(m_config.suite, "#!/bin/sh\necho '{\"load\": \"not-found\"}'\nexit 4\n", true);
        latest(u"v0.4.0"_s);
        QCOMPARE(update().code, 0);
        QCOMPARE(current(), release(u"0.4.0"_s));
        QCOMPARE(m_ambient->requests.size(), 0);
    }

    void aSuiteThatDoesNotSayIsNotGoodNews_data()
    {
        QTest::addColumn<QByteArray>("services");
        QTest::addColumn<QByteArray>("suite");
        const QByteArray bySuite = R"({"backend": "suite"})";
        const QByteArray byNobody = R"({"backend": "none"})";
        const QByteArray loaded = "echo '{\"load\": \"loaded\", \"active\": \"waiting\"}'\n";
        const QByteArray unknown = "echo '{\"load\": \"not-found\"}'\n";
        QTest::newRow("gone") << bySuite << ""_ba;
        QTest::newRow("gone, older record") << "{}"_ba << ""_ba;
        QTest::newRow("gone, damaged record") << "{"_ba << ""_ba;
        QTest::newRow("forgot the service") << bySuite << unknown + "exit 4\n";
        QTest::newRow("garbled") << bySuite << "echo waiting\n"_ba;
        QTest::newRow("garbled, by nobody") << byNobody << "echo not-found\nexit 4\n"_ba;
        QTest::newRow("failed") << bySuite << loaded + "exit 1\n";
        QTest::newRow("failed, by nobody") << byNobody << unknown + "exit 1\n";
        QTest::newRow("hangs") << bySuite << loaded + "exec sleep 30\n";
        QTest::newRow("hangs, by nobody") << byNobody << unknown + "exec sleep 30\n";
    }

    void aSuiteThatDoesNotSayIsNotGoodNews()
    {
        QFETCH(const QByteArray, services);
        QFETCH(const QByteArray, suite);
        writeFile(data() + u"/services.json"_s, services);
        m_config.suite = m_dir->path() + u"/bigscreen-suite"_s;
        m_config.suiteTimeoutMs = 500;
        if (!suite.isEmpty())
            writeFile(m_config.suite, "#!/bin/sh\n" + suite, true);
        // The release does not answer: the one before is back, and it is not tried again.
        latest(u"v0.3.0"_s);
        answers(u"0.2.0"_s);
        QCOMPARE(update().code, 1);
        QCOMPARE(current(), release(u"0.2.0"_s));
        QCOMPARE(record().result, u"v0.3.0 did not start; back to 0.2.0"_s);
        QCOMPARE(badTags(), QStringList { u"v0.3.0"_s });
        // One that does answer needs nobody to speak for it.
        latest(u"v0.4.0"_s);
        answers(u"0.4.0"_s);
        QCOMPARE(update().code, 0);
        QCOMPARE(record().result, u"Updated to v0.4.0"_s);
    }

    void aReleaseThatCannotBeUsedHereIsNotCalledADownload()
    {
        latest(u"v0.3.0"_s);
        m_config.environment.insert(u"STUB_GET_REPORT"_s,
            u"the released programs cannot be used (they need Qt 7), and cmake is needed to build it. Install the tools once: apk add cmake"_s);
        const Result result = update();
        QCOMPARE(result.code, 1);
        const QString why
            = u"cannot be installed here: "_s + m_config.environment.value(u"STUB_GET_REPORT"_s);
        QCOMPARE(record().result, u"v0.3.0 "_s + why);
        QCOMPARE(result.err,
            u"plasma-ambient: Plasma Ambient 0.3.0 "_s + why + u"; nothing was switched.\n"_s);
        QCOMPARE(badTags(), QStringList()); // tried again when the tools may be there
        m_config.environment.insert(u"STUB_GET_REPORT"_s, u"the build failed. That is all."_s);
        QCOMPARE(update().err,
            u"plasma-ambient: Plasma Ambient 0.3.0 cannot be installed here: the build failed. That is all. Nothing was switched.\n"_s);
    }

    // systemd and the suite make a failed run again within the hour, for a network that is not up
    // yet. Missing tools are still missing then: one try a night, and the next night looks again.
    void missingToolsAreLookedForOnceANight()
    {
        latest(u"v0.3.0"_s);
        QProcessEnvironment &env = m_config.environment;
        env.insert(u"PLASMA_AMBIENT_NIGHTLY"_s, u"1"_s);
        env.insert(u"STUB_GET_REPORT"_s, u"cmake is needed to build it"_s);
        const QString why = u"cannot be installed here: cmake is needed to build it"_s;
        for (int night = 1; night < 3; ++night) {
            const Result result = update();
            QCOMPARE(result.code, 0);
            QCOMPARE(result.err,
                u"plasma-ambient: Plasma Ambient 0.3.0 "_s + why + u"; nothing was switched.\n"_s);
            QCOMPARE(record().result, u"v0.3.0 "_s + why);
            QCOMPARE(log().size(), night);
        }
        // A download that fails is tried again in the same night, and a person hears of both.
        env.remove(u"STUB_GET_REPORT"_s);
        env.insert(u"STUB_GET_FAIL"_s, u"1"_s);
        QCOMPARE(update().code, 1);
        env.remove(u"PLASMA_AMBIENT_NIGHTLY"_s);
        env.insert(u"STUB_GET_REPORT"_s, u"cmake is needed to build it"_s);
        QCOMPARE(update().code, 1);
    }

    void aReleaseBuiltHereIsSaid()
    {
        latest(u"v0.3.0"_s);
        answers(u"0.3.0"_s);
        m_config.environment.insert(u"STUB_GET_BUILT"_s, u"they need Qt 7"_s);
        m_ambient->state = u"running"_s;
        QCOMPARE(update().code, 0);
        const QString built
            = u"; built here, because the released programs cannot be used (they need Qt 7)"_s;
        QCOMPARE(record().result, u"v0.3.0 is staged, waiting until nothing is showing"_s + built);
        // Also when it is switched to by a later run.
        m_ambient->state = u"idle"_s;
        const Result result = update();
        QCOMPARE(record().result, u"Updated to v0.3.0"_s + built);
        QVERIFY(result.out.endsWith(u"is updated to 0.3.0"_s + built + u".\n"_s));
        // And as long as it is installed.
        for (int night = 0; night < 2; ++night) {
            QVERIFY(update().out.endsWith(u"is up to date"_s + built + u".\n"_s));
            QCOMPARE(record().result, u"Up to date (latest: v0.3.0)"_s + built);
        }
    }

    void aFailedBuildIsNotTriedEveryNight()
    {
        writeFile(data() + u"/build-failed"_s, "0.3.0\nthe build failed. Not again.\n");
        const QString why = u"v0.3.0 cannot be installed here: the build failed. Not again."_s;
        latest(u"v0.3.0"_s);
        answers(u"0.3.0"_s);
        QProcessEnvironment &env = m_config.environment;
        const QString self = QString::number(QCoreApplication::applicationPid());
        for (const auto &[name, value] : { std::pair { u"SYSTEMD_EXEC_PID"_s, self },
                 std::pair { u"PLASMA_AMBIENT_NIGHTLY"_s, u"1"_s } }) {
            env.insert(name, value);
            const Result result = update();
            env.remove(name);
            QCOMPARE(result.code, 0);
            QCOMPARE(result.out, u"Staying on Plasma Ambient 0.2.0. "_s + why + u'\n');
            QCOMPARE(record().result, why);
            QCOMPARE(log(), QStringList());
        }
        // A newer release is tried at night too.
        env.insert(u"SYSTEMD_EXEC_PID"_s, self);
        env.insert(u"STUB_GET_FAIL"_s, u"1"_s);
        latest(u"v0.3.1"_s);
        QCOMPARE(update().code, 1);
        QCOMPARE(log().size(), 1);
        // And a person is obeyed, also in a terminal that something of systemd started.
        env.remove(u"STUB_GET_FAIL"_s);
        env.insert(u"SYSTEMD_EXEC_PID"_s, u"1"_s);
        latest(u"v0.3.0"_s);
        QCOMPARE(update().code, 0);
        QCOMPARE(record().result, u"Updated to v0.3.0"_s);
    }

    void absentServiceCountsAsIdle()
    {
        latest(u"v0.3.0"_s);
        m_ambient->unpublish();
        const Result result = update();
        // It switches; nothing answers the health check, so it goes back.
        QCOMPARE(log().mid(1),
            (QStringList { u"install.sh(0.3.0) --activate 0.3.0"_s,
                u"install.sh(0.2.0) --activate 0.2.0"_s }));
        QCOMPARE(result.code, 1);
    }

    void devBuildNeverUpdates()
    {
        latest(u"v0.3.0"_s);
        m_config.runningVersion = u"0.0.0-dev"_s;
        Result result = update();
        QCOMPARE(result.code, 0);
        QCOMPARE(result.out,
            u"plasma-ambient 0.0.0-dev was not installed by install.sh; it does not update itself.\n"_s);
        // A release build that is not under the installed layout.
        m_config.runningVersion = u"0.2.0"_s;
        QFile::remove(data() + u"/current"_s);
        result = update();
        QCOMPARE(result.code, 0);
        QVERIFY(result.out.contains(u"does not update itself"_s));
        QCOMPARE(m_github->requests.size(), 0);
        QCOMPARE(log(), QStringList());
    }

    void fromEnvironmentUsesTheInstalledLayout()
    {
        const QByteArray home = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", m_dir->path().toUtf8() + "/share");
        qunsetenv("PLASMA_AMBIENT_RELEASES");
        UpdaterConfig config = UpdaterConfig::fromEnvironment();
        QCOMPARE(config.releases,
            QUrl(u"https://github.com/Plasma-Bigscreen-Suite/plasma-ambient/releases"_s));
        QCOMPARE(config.dataDir, m_dir->path() + u"/share/plasma-ambient"_s);
        QCOMPARE(config.runningVersion, QStringLiteral(AMBIENT_VERSION));
        QCOMPARE(config.requestTimeoutMs, 20000);
        QCOMPARE(config.healthTimeoutMs, 30000);
        QCOMPARE(config.scriptTimeoutMs, 2 * 60 * 60 * 1000);
        QCOMPARE(config.suite, QDir::homePath() + u"/.local/bin/bigscreen-suite"_s);
        qputenv("PLASMA_AMBIENT_RELEASES", "https://example.org/releases");
        config = UpdaterConfig::fromEnvironment();
        QCOMPARE(config.releases, QUrl(u"https://example.org/releases"_s));
        QCOMPARE(config.environment.value(u"PLASMA_AMBIENT_RELEASES"_s),
            u"https://example.org/releases"_s);
        qunsetenv("PLASMA_AMBIENT_RELEASES");
        qputenv("XDG_DATA_HOME", home);
    }
};

QTEST_GUILESS_MAIN(TestUpdater)
#include "test_updater.moc"
