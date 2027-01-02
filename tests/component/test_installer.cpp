// packaging/install.sh and packaging/get.sh in a StubHome: release trees whose programs are
// scripts, stubs for systemctl, curl, cmake, qtpaths6, uname, id and the desktop tools. Nothing
// touches the real session, systemd or the network.
#include "stubhome.h"

#include <QFileInfo>
#include <QtTest>

using namespace fake;
using namespace Qt::StringLiterals;

namespace {

const QString kVersion = u"0.2.0"_s;

} // namespace

class TestInstaller : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<StubHome> s;

    // A prebuilt release of `version` (its programs' self-check follows STUB_PREBUILT_SELF_CHECK),
    // its source tarball, and the tree a source build installs (STUB_BUILT_SELF_CHECK).
    QString release(const QString &version = kVersion, const QString &qt = u"6.8.3"_s,
        const QString &arch = u"x86_64"_s)
    {
        const QString script = makeReleaseTree(
            s->root() + u"/release-"_s + version, version, u"STUB_PREBUILT_SELF_CHECK"_s, qt, arch);
        makeReleaseTree(
            s->root() + u"/built-"_s + version, version, u"STUB_BUILT_SELF_CHECK"_s, qt, arch);
        s->env.insert(u"STUB_BUILT_TREE"_s, s->root() + u"/built-"_s + version);
        const QString src = s->root() + u"/src/plasma-ambient-"_s + version;
        writeFile(src + u"/VERSION"_s, version.toUtf8() + "\n");
        writeFile(src + u"/CMakeLists.txt"_s, "project(plasma-ambient)\n");
        QDir().mkpath(src + u"/packaging"_s);
        for (const QString &file :
            { u"install.sh"_s, u"fits.awk"_s, u"services.json.in"_s, u"capabilities.toml"_s })
            QFile::copy(sourceDir() + u"/packaging/"_s + file, src + u"/packaging/"_s + file);
        runTool(QStandardPaths::findExecutable(u"tar"_s),
            { u"-czf"_s, tarball(version), u"plasma-ambient-"_s + version }, s->root() + u"/src"_s);
        return script;
    }

    QString tarball(const QString &version = kVersion) const
    {
        return s->root() + u"/plasma-ambient-"_s + version + u"-source.tar.gz"_s;
    }

    ScriptResult install(const QString &script, const QStringList &arguments = { },
        const QProcessEnvironment &extra = { })
    {
        const ScriptResult result = s->run(script, arguments, extra);
        if (result.exitCode != 0)
            qDebug().noquote() << result.out << result.err;
        return result;
    }

    QString current() const { return QFileInfo(s->data() + u"/current"_s).symLinkTarget(); }
    bool builtFromSource() const { return s->logged(u"cmake --install"_s); }

    // What get.sh downloads: the prebuilt and source tarballs of `version` and SHA256SUMS.
    QString publish(const QString &version = kVersion, const QString &qt = u"6.8.3"_s)
    {
        release(version, qt);
        const QString dir = s->root() + u"/published"_s;
        QDir().mkpath(dir);
        const QString name = u"plasma-ambient-"_s + version + u"-x86_64"_s;
        QFile::rename(s->root() + u"/release-"_s + version, s->root() + u"/"_s + name);
        runTool(QStandardPaths::findExecutable(u"tar"_s),
            { u"-czf"_s, dir + u"/"_s + name + u".tar.gz"_s, name }, s->root());
        QFile::copy(tarball(version), dir + u"/plasma-ambient-"_s + version + u"-source.tar.gz"_s);
        QByteArray sums;
        for (const QString &file : QDir(dir).entryList({ u"*.tar.gz"_s }, QDir::Files)) {
            sums
                += QCryptographicHash::hash(readFile(dir + u'/' + file), QCryptographicHash::Sha256)
                       .toHex()
                + "  " + file.toUtf8() + "\n";
        }
        writeFile(dir + u"/SHA256SUMS"_s, sums);
        s->env.insert(u"STUB_RELEASES_DIR"_s, dir);
        s->env.insert(u"STUB_LATEST_URL"_s,
            u"https://github.com/Plasma-Bigscreen-Suite/plasma-ambient/releases/tag/v"_s + version);
        return dir;
    }

    ScriptResult get(const QStringList &arguments = { }, const QProcessEnvironment &extra = { })
    {
        return install(sourceDir() + u"/packaging/get.sh"_s, arguments, extra);
    }

private Q_SLOTS:
    void init() { s = std::make_unique<StubHome>(); }

    void cleanup()
    {
        QVERIFY2(!s->logged(u"SUDO"_s), "an installer called sudo");
        s.reset();
    }

    void freshInstallLaysOutEverything()
    {
        const ScriptResult result = install(release());
        QCOMPARE(result.exitCode, 0);
        QVERIFY(result.out.contains(u"Plasma Ambient 0.2.0 is installed."_s));
        QVERIFY(!builtFromSource());
        QCOMPARE(current(), s->data() + u"/releases/0.2.0"_s);
        QVERIFY(s->logged(u"service 0.2.0 --self-check"_s));
        const QString data = s->data();
        const QString unit = QString::fromUtf8(readFile(s->units() + u"/plasma-ambient.service"_s));
        QVERIFY(unit.contains(u"ExecStart="_s + data + u"/current/bin/plasma-ambient-service\n"_s));
        QVERIFY(unit.contains(u"BusName=org.bigscreen.Ambient"_s));
        // Decoded frames stay on the GPU, whatever the session's environment says.
        QVERIFY(unit.contains(u"\nUnsetEnvironment=QT_DISABLE_HW_TEXTURES_CONVERSION\n"_s));
        QVERIFY(!unit.contains(u'@'));
        QVERIFY(QString::fromUtf8(readFile(s->units() + u"/plasma-ambient-update.service"_s))
                .contains(u"ExecStart="_s + data + u"/current/bin/plasma-ambient update"_s));
        // Nightly, and at every start of the session.
        const QString timer
            = QString::fromUtf8(readFile(s->units() + u"/plasma-ambient-update.timer"_s));
        QVERIFY(timer.contains(u"OnCalendar=*-*-* 04:50:00\n"_s));
        QVERIFY(timer.contains(u"OnStartupSec=2min\n"_s));
        const QString share = s->home() + u"/.local/share"_s;
        QVERIFY(
            QString::fromUtf8(readFile(share + u"/dbus-1/services/org.bigscreen.Ambient.service"_s))
                .contains(u"SystemdService=plasma-ambient.service"_s));
        const QString settingsEntry
            = QString::fromUtf8(readFile(share + u"/applications/plasma-ambient.desktop"_s));
        QVERIFY(settingsEntry.contains(u"Name=Ambient Settings"_s));
        QVERIFY(settingsEntry.contains(
            u"Exec="_s + s->home() + u"/.local/bin/plasma-ambient settings"_s));
        const QString linkEntry
            = QString::fromUtf8(readFile(share + u"/applications/plasma-ambient-url.desktop"_s));
        QVERIFY(linkEntry.contains(u"MimeType=x-scheme-handler/plasma-ambient;"_s));
        QVERIFY(linkEntry.contains(u"NoDisplay=true"_s));
        QCOMPARE(QFileInfo(s->home() + u"/.local/bin/plasma-ambient"_s).symLinkTarget(),
            data + u"/current/bin/plasma-ambient"_s);
        QVERIFY(QFileInfo(data + u"/current/share/plasma-ambient/get.sh"_s).isFile());
        QVERIFY(QFileInfo(data + u"/current/bin/plasma-ambient-service"_s).isExecutable());
        QVERIFY(s->logged(u"systemctl --user daemon-reload"_s));
        QVERIFY(s->logged(u"systemctl --user enable plasma-ambient.service"_s));
        QVERIFY(s->logged(u"systemctl --user restart plasma-ambient.service"_s));
        QVERIFY(s->logged(u"systemctl --user enable --now plasma-ambient-update.timer"_s));
        QVERIFY(s->logged(u"update-desktop-database "_s));
        QVERIFY(s->logged(
            u"xdg-mime default plasma-ambient-url.desktop x-scheme-handler/plasma-ambient"_s));
        QVERIFY(!QFile::exists(data + u"/releases/0.2.0.new"_s));
        QVERIFY(!QFile::exists(data + u"/current.new"_s));
        QCOMPARE(QDir(s->root() + u"/tmp"_s).entryList(QDir::NoDotAndDotDot | QDir::AllEntries),
            QStringList());
    }

    void noAutoUpdateLeavesTimerOff()
    {
        QCOMPARE(install(release(), { u"--no-auto-update"_s }).exitCode, 0);
        QVERIFY(s->logged(u"systemctl --user disable --now plasma-ambient-update.timer"_s));
        // A second installation does not turn it on.
        QVERIFY(install(release()).out.contains(u"nightly update is switched off and stays off"_s));
        QVERIFY(!s->logged(u"systemctl --user enable --now plasma-ambient-update.timer"_s));
    }

    void upgradeKeepsSettingsAndPreviousRelease()
    {
        QCOMPARE(install(release(u"0.1.0"_s)).exitCode, 0);
        const QString settings = s->home() + u"/.config/plasma-ambient/settings.json"_s;
        writeFile(settings, "{\"interval\": 60}\n");
        QCOMPARE(install(release()).exitCode, 0);
        QCOMPARE(current(), s->data() + u"/releases/0.2.0"_s);
        QVERIFY(QFileInfo(s->data() + u"/releases/0.1.0/bin/plasma-ambient-service"_s).exists());
        QCOMPARE(readFile(settings), QByteArray("{\"interval\": 60}\n"));
        // The same version again replaces the running copy in place.
        QCOMPARE(install(release()).exitCode, 0);
        QCOMPARE(current(), s->data() + u"/releases/0.2.0"_s);
        QVERIFY(QFileInfo(s->data() + u"/releases/0.1.0"_s).exists());
        QVERIFY(!QFile::exists(s->data() + u"/releases/0.2.0.old"_s));
    }

    void prunesOlderReleases()
    {
        QCOMPARE(install(release(u"0.1.0"_s)).exitCode, 0);
        QCOMPARE(install(release(u"0.2.0"_s)).exitCode, 0);
        QCOMPARE(install(release(u"0.3.0"_s)).exitCode, 0);
        QCOMPARE(QDir(s->data() + u"/releases"_s).entryList(QDir::Dirs | QDir::NoDotAndDotDot),
            (QStringList { u"0.2.0"_s, u"0.3.0"_s }));
    }

    void uninstallKeepsFilesAfterStopFailure_data()
    {
        QTest::addColumn<QString>("unit");
        QTest::newRow("timer") << QStringLiteral("plasma-ambient-update.timer");
        QTest::newRow("service") << QStringLiteral("plasma-ambient.service");
    }

    void uninstallKeepsFilesAfterStopFailure()
    {
        QFETCH(QString, unit);
        QCOMPARE(install(release()).exitCode, 0);
        const QString script
            = s->data() + QStringLiteral("/current/share/plasma-ambient/install.sh");
        const QString stub = s->pathDir() + QStringLiteral("/systemctl");
        QVERIFY(QFile::remove(stub));
        QVERIFY(writeFile(stub,
            "#!/bin/sh\ncase \"$*\" in *\"" + unit.toUtf8() + "\"*) exit 1 ;; esac\nexit 0\n",
            true));
        const ScriptResult result = s->run(script, { QStringLiteral("--uninstall") });
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(unit));
        QVERIFY(QFile::exists(s->data()));
        QVERIFY(QFile::exists(s->units() + QStringLiteral("/plasma-ambient.service")));
        QVERIFY(QFile::exists(script));
        QVERIFY(writeFile(
            stub, readFile(sourceDir() + QStringLiteral("/tests/fixtures/stubs/systemctl")), true));
        QCOMPARE(s->run(script, { QStringLiteral("--uninstall") }).exitCode, 0);
        QVERIFY(!QFile::exists(s->data()));
    }

    void uninstallRemovesEverythingButSettings()
    {
        QCOMPARE(install(release()).exitCode, 0);
        writeFile(s->home() + u"/.config/plasma-ambient/settings.json"_s, "{}\n");
        writeFile(s->home() + u"/.config/plasma-ambient/secrets.json"_s, "{}\n");
        const ScriptResult result = install(release(), { u"--uninstall"_s });
        QCOMPARE(result.exitCode, 0);
        QVERIFY(s->logged(u"systemctl --user disable --now plasma-ambient-update.timer"_s));
        QVERIFY(s->logged(u"systemctl --user disable --now plasma-ambient.service"_s));
        QVERIFY(!QFile::exists(s->data()));
        QVERIFY(!QFile::exists(s->units() + u"/plasma-ambient.service"_s));
        QVERIFY(!QFile::exists(s->units() + u"/plasma-ambient-update.timer"_s));
        QVERIFY(!QFileInfo::exists(s->home() + u"/.local/bin/plasma-ambient"_s));
        QVERIFY(!QFile::exists(
            s->home() + u"/.local/share/dbus-1/services/org.bigscreen.Ambient.service"_s));
        QVERIFY(!QFile::exists(s->home() + u"/.local/share/applications/plasma-ambient.desktop"_s));
        QVERIFY(QFile::exists(s->home() + u"/.config/plasma-ambient/settings.json"_s));
        QVERIFY(result.out.contains(u".config/plasma-ambient"_s));
        QVERIFY(result.out.contains(u".cache/plasma-ambient"_s));
    }

    void tooNewQtInBuildInfoGoesToSourceBuild()
    {
        const QString script = release(kVersion, u"6.12.0"_s);
        // Without the source: install.sh asks for it and changes nothing.
        ScriptResult result = install(script);
        QCOMPARE(result.exitCode, 76);
        QVERIFY(result.out.contains(u"they need Qt 6.12.0 or newer, this has 6.11.1"_s));
        QVERIFY(!QFile::exists(s->data() + u"/current"_s));
        result = install(script, { u"--source-tarball"_s, tarball() });
        QCOMPARE(result.exitCode, 0);
        QVERIFY(builtFromSource());
        QVERIFY(s->log().join(u'\n').contains(u"-DAMBIENT_TESTS=OFF"_s));
        QVERIFY(s->log().join(u'\n').contains(u"-DAMBIENT_VERSION=0.2.0"_s));
        QCOMPARE(current(), s->data() + u"/releases/0.2.0"_s);
        // No Qt at all, another architecture: the same.
        s->env.insert(u"STUB_QT"_s, QString());
        result = install(script);
        QCOMPARE(result.exitCode, 76);
        QVERIFY(result.out.contains(u"this has no Qt"_s));
        s->env.insert(u"STUB_QT"_s, u"6.12.1"_s);
        QProcessEnvironment arm;
        arm.insert(u"STUB_ARCH"_s, u"aarch64"_s);
        result = install(script, { }, arm);
        QCOMPARE(result.exitCode, 76);
        QVERIFY(result.out.contains(u"they are for x86_64, this is aarch64"_s));
    }

    void failingSelfCheckGoesToSourceBuild()
    {
        QProcessEnvironment env;
        env.insert(u"STUB_PREBUILT_SELF_CHECK"_s, u"1"_s);
        const ScriptResult result = install(release(), { u"--source-tarball"_s, tarball() }, env);
        QCOMPARE(result.exitCode, 0);
        QVERIFY(builtFromSource());
        QVERIFY(result.out.contains(u"they do not start here"_s));
    }

    void forcedSourceBuildSkipsThePrebuilt()
    {
        QProcessEnvironment env;
        env.insert(u"PLASMA_AMBIENT_FORCE_SOURCE"_s, u"1"_s);
        const QString script = release();
        ScriptResult result = install(script, { }, env);
        QCOMPARE(result.exitCode, 76);
        QVERIFY(result.out.contains(u"PLASMA_AMBIENT_FORCE_SOURCE is set"_s));
        result = install(script, { u"--source-tarball"_s, tarball() }, env);
        QCOMPARE(result.exitCode, 0);
        QVERIFY(builtFromSource());
        QCOMPARE(current(), s->data() + u"/releases/0.2.0"_s);
    }

    void sourceTreeBuilds()
    {
        // packaging/install.sh in an unpacked source tarball (what get.sh runs elsewhere).
        release();
        const QString tree = s->root() + u"/src/plasma-ambient-0.2.0"_s;
        const ScriptResult result = install(tree + u"/packaging/install.sh"_s);
        QCOMPARE(result.exitCode, 0);
        QVERIFY(builtFromSource());
        QVERIFY(s->log().join(u'\n').contains(u"cmake -S "_s + tree));
        QCOMPARE(current(), s->data() + u"/releases/0.2.0"_s);
    }

    void sourceBuildWithoutToolsStopsAndLeavesExistingInstall()
    {
        QCOMPARE(install(release(u"0.1.0"_s)).exitCode, 0);
        const QString script = release(kVersion, u"6.12.0"_s);
        writeFile(s->pathDir() + u"/apt"_s, "#!/bin/sh\n", true);
        // No cmake, then no compiler.
        for (const QString &tool : { u"cmake"_s, u"c++"_s }) {
            QVERIFY(QFile::remove(s->pathDir() + u'/' + tool));
            const QByteArray before = treeHash(s->home());
            const ScriptResult result = install(script, { u"--source-tarball"_s, tarball() });
            QCOMPARE(result.exitCode, 1);
            QVERIFY(result.err.contains(u"cmake and a C++ compiler are needed"_s));
            QVERIFY(result.err.contains(u"sudo apt install cmake g++"_s));
            QVERIFY(result.err.contains(u"Nothing that was installed before has been changed"_s));
            QVERIFY(!builtFromSource());
            QCOMPARE(treeHash(s->home()), before);
            QCOMPARE(current(), s->data() + u"/releases/0.1.0"_s);
            QFile::link(
                sourceDir() + u"/tests/fixtures/stubs/"_s + tool, s->pathDir() + u'/' + tool);
        }
    }

    void sourceBuildFailureLeavesExistingInstall()
    {
        QCOMPARE(install(release(u"0.1.0"_s)).exitCode, 0);
        const QString script = release(kVersion, u"6.12.0"_s);
        const QString record = s->data() + u"/build-failed"_s;
        for (const QString &step : { u"configure"_s, u"build"_s, u"install"_s }) {
            const QByteArray before = treeHash(s->home());
            QProcessEnvironment env;
            env.insert(u"STUB_CMAKE_FAIL"_s, step);
            const ScriptResult result = install(script, { u"--source-tarball"_s, tarball() }, env);
            QCOMPARE(result.exitCode, 1);
            QVERIFY(result.err.contains(u"Nothing that was installed before has been changed"_s));
            // Only that it failed is written down, for the nightly update; what could not be
            // configured lacks something and did not fail.
            QCOMPARE(readFile(record).startsWith("0.2.0\n"), step != u"configure"_s);
            QFile::remove(record);
            QCOMPARE(treeHash(s->home()), before);
        }
        // Programs that were built but do not start.
        const QByteArray before = treeHash(s->home());
        QProcessEnvironment env;
        env.insert(u"STUB_BUILT_SELF_CHECK"_s, u"1"_s);
        const ScriptResult result = install(script, { u"--source-tarball"_s, tarball() }, env);
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(u"do not start"_s));
        QVERIFY(QFile::remove(record));
        QCOMPARE(treeHash(s->home()), before);
        // A source tarball that is not there or not a tarball.
        QCOMPARE(
            install(script, { u"--source-tarball"_s, s->root() + u"/none.tar.gz"_s }).exitCode, 1);
        writeFile(s->root() + u"/bad.tar.gz"_s, "not a tarball");
        QCOMPARE(
            install(script, { u"--source-tarball"_s, s->root() + u"/bad.tar.gz"_s }).exitCode, 1);
        QCOMPARE(treeHash(s->home()), before);
        QCOMPARE(current(), s->data() + u"/releases/0.1.0"_s);
    }

    void stageOnlyDoesNotSwitch()
    {
        QCOMPARE(install(release(u"0.1.0"_s)).exitCode, 0);
        s->clearLog();
        const ScriptResult result = install(release(), { u"--stage-only"_s });
        QCOMPARE(result.exitCode, 0);
        QVERIFY(result.out.contains(u"Plasma Ambient 0.2.0 is staged."_s));
        QCOMPARE(current(), s->data() + u"/releases/0.1.0"_s);
        QVERIFY(QFileInfo(s->data() + u"/releases/0.2.0/bin/plasma-ambient-service"_s).exists());
        QVERIFY(!s->logged(u"systemctl"_s));
    }

    void activateSwitchesAtomically()
    {
        QCOMPARE(install(release(u"0.1.0"_s)).exitCode, 0);
        QCOMPARE(install(release(), { u"--stage-only"_s }).exitCode, 0);
        QCOMPARE(install(release(u"0.3.0"_s), { u"--stage-only"_s }).exitCode, 0);
        s->clearLog();
        const QString installer = s->data() + u"/releases/0.1.0/share/plasma-ambient/install.sh"_s;
        ScriptResult result = install(installer, { u"--activate"_s, u"0.2.0"_s });
        QCOMPARE(result.exitCode, 0);
        QCOMPARE(current(), s->data() + u"/releases/0.2.0"_s);
        QVERIFY(s->logged(u"systemctl --user daemon-reload"_s));
        QVERIFY(s->logged(u"systemctl --user restart plasma-ambient.service"_s));
        // The timer is left as it was.
        QVERIFY(!s->logged(u"systemctl --user enable --now plasma-ambient-update.timer"_s));
        QVERIFY(!QFile::exists(s->data() + u"/current.new"_s));
        // The previous release stays for a rollback; the one never used goes.
        QCOMPARE(QDir(s->data() + u"/releases"_s).entryList(QDir::Dirs | QDir::NoDotAndDotDot),
            (QStringList { u"0.1.0"_s, u"0.2.0"_s }));
        // Back again.
        result = install(installer, { u"--activate"_s, u"0.1.0"_s });
        QCOMPARE(result.exitCode, 0);
        QCOMPARE(current(), s->data() + u"/releases/0.1.0"_s);
        // Not staged, or not a version.
        QCOMPARE(install(installer, { u"--activate"_s, u"9.9.9"_s }).exitCode, 1);
        QCOMPARE(install(installer, { u"--activate"_s, u"../x"_s }).exitCode, 1);
        QCOMPARE(current(), s->data() + u"/releases/0.1.0"_s);
    }

    void refusesToRunAsRoot()
    {
        QProcessEnvironment env;
        env.insert(u"STUB_UID"_s, u"0"_s);
        const ScriptResult result = install(release(), { }, env);
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(u"not as root"_s));
        QVERIFY(!QFile::exists(s->data()));
    }

    void usageErrors()
    {
        const QString script = release();
        QCOMPARE(install(script, { u"--bogus"_s }).exitCode, 2);
        QCOMPARE(install(script, { u"--activate"_s }).exitCode, 2);
        const ScriptResult help = install(script, { u"--help"_s });
        QCOMPARE(help.exitCode, 0);
        QVERIFY(help.out.contains(u"--stage-only"_s));
        // A directory that is not a release.
        QCOMPARE(install(script, { u"--from"_s, s->root() }).exitCode, 1);
        QVERIFY(!QFile::exists(s->data() + u"/current"_s));
    }

    void getInstallsTheLatestRelease()
    {
        publish();
        const ScriptResult result = get();
        QCOMPARE(result.exitCode, 0);
        QCOMPARE(current(), s->data() + u"/releases/0.2.0"_s);
        QVERIFY(!builtFromSource());
        // The source is not downloaded when the prebuilt programs fit.
        QVERIFY(!s->logged(u"curl -fsSL --max-time 300 -o"_s)
            || !s->log().join(u'\n').contains(u"-source.tar.gz"_s));
        // Options reach install.sh.
        QCOMPARE(get({ u"--no-auto-update"_s }).exitCode, 0);
        QVERIFY(s->logged(u"systemctl --user disable --now plasma-ambient-update.timer"_s));
    }

    void getBuildsFromSourceWhenThePrebuiltDoesNotFit()
    {
        publish(kVersion, u"6.12.0"_s);
        const ScriptResult result = get();
        QCOMPARE(result.exitCode, 0);
        QVERIFY(builtFromSource());
        QVERIFY(s->log().join(u'\n').contains(u"plasma-ambient-0.2.0-source.tar.gz"_s));
        QCOMPARE(current(), s->data() + u"/releases/0.2.0"_s);
    }

    void getOnOtherMachinesBuildsTheSource()
    {
        publish();
        QProcessEnvironment arm;
        arm.insert(u"STUB_ARCH"_s, u"aarch64"_s);
        const ScriptResult result = get({ }, arm);
        QCOMPARE(result.exitCode, 0);
        QVERIFY(builtFromSource());
        QVERIFY(!s->log().join(u'\n').contains(u"x86_64.tar.gz"_s));
    }

    void getTakesAChosenVersion()
    {
        publish();
        s->env.remove(u"STUB_LATEST_URL"_s);
        QProcessEnvironment env;
        env.insert(u"PLASMA_AMBIENT_VERSION"_s, u"v0.2.0"_s);
        QCOMPARE(get({ }, env).exitCode, 0);
        QCOMPARE(current(), s->data() + u"/releases/0.2.0"_s);
        for (const QString &bad : { u"0.2.0"_s, u"v0.2.0/x"_s, u"v0.2.x"_s, u"v1.2.3 x"_s }) {
            env.insert(u"PLASMA_AMBIENT_VERSION"_s, bad);
            const ScriptResult result = get({ }, env);
            QCOMPARE(result.exitCode, 1);
            QVERIFY(result.err.contains(u"Not a release version"_s));
        }
    }

    void getOfflineChangesNothing()
    {
        QProcessEnvironment env;
        env.insert(u"STUB_CURL_FAIL"_s, u"1"_s);
        ScriptResult result = get({ }, env);
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(u"Is this computer online?"_s));
        QVERIFY(!QFile::exists(s->data()));
        // The release is there, but its files are not.
        s->env.insert(u"STUB_LATEST_URL"_s,
            u"https://github.com/Plasma-Bigscreen-Suite/plasma-ambient/releases/tag/v0.2.0"_s);
        result = get();
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(u"Cannot download SHA256SUMS"_s));
        const QString dir = publish();
        QFile::remove(dir + u"/plasma-ambient-0.2.0-x86_64.tar.gz"_s);
        result = get();
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(u"Cannot download plasma-ambient-0.2.0-x86_64.tar.gz"_s));
        QVERIFY(!QFile::exists(s->data()));
    }

    void checksumMismatchStopsBeforeUnpacking()
    {
        const QString dir = publish();
        // The tarball changed after SHA256SUMS was made.
        QFile tarball(dir + u"/plasma-ambient-0.2.0-x86_64.tar.gz"_s);
        QVERIFY(tarball.open(QIODevice::Append));
        tarball.write("x");
        tarball.close();
        ScriptResult result = get();
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(u"do not match SHA256SUMS"_s));
        QVERIFY(!s->logged(u"service "_s));
        QVERIFY(!QFile::exists(s->data()));
        // A file SHA256SUMS does not list.
        writeFile(dir + u"/SHA256SUMS"_s, "0000  something-else.tar.gz\n");
        result = get();
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(u"is not listed in SHA256SUMS"_s));
        QVERIFY(!QFile::exists(s->data()));
    }

    void truncatedGetShRunsNothing()
    {
        publish();
        const QByteArray script = readFile(sourceDir() + u"/packaging/get.sh"_s);
        s->run(QString(), { }, { }, script.left(script.size() / 2));
        QVERIFY(!s->logged(u"curl"_s));
        QVERIFY(!QFile::exists(s->data()));
        // The whole file through a pipe works.
        QCOMPARE(s->run(QString(), { }, { }, script).exitCode, 0);
        QCOMPARE(current(), s->data() + u"/releases/0.2.0"_s);
    }

    void getNeedsItsTools()
    {
        // Without sha256sum nothing is downloaded.
        QFile::remove(s->pathDir() + u"/sha256sum"_s);
        const ScriptResult result = get();
        QCOMPARE(result.exitCode, 1);
        QVERIFY(result.err.contains(u"get.sh needs sha256sum"_s));
        QVERIFY(!s->logged(u"curl"_s));
    }
};

QTEST_GUILESS_MAIN(TestInstaller)
#include "test_installer.moc"
