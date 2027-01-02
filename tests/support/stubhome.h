// A throw-away home for the installer scripts: a temporary HOME, and a PATH that holds only the
// stubs of tests/fixtures/stubs (curl, systemctl, cmake, qtpaths6, ...) and links to the few real
// tools the scripts need. Every stub logs its arguments to $STUB_LOG; nothing reaches the real
// user session, systemd or the network.
#pragma once

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace fake {

struct ScriptResult {
    int exitCode = -1;
    QString out;
    QString err;
};

inline QString sourceDir()
{
    return QStringLiteral(AMBIENT_SOURCE_DIR);
}

inline bool writeFile(const QString &path, const QByteArray &content, bool executable = false)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    file.write(content);
    file.close();
    if (executable)
        file.setPermissions(file.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeUser);
    return true;
}

inline QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Runs a program to the end in `cwd` (tar for the fixtures).
inline int runTool(const QString &program, const QStringList &arguments, const QString &cwd = { })
{
    QProcess process;
    process.setWorkingDirectory(cwd);
    process.start(program, arguments);
    process.waitForFinished(60000);
    return process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
}

// Every path under `dir` with its kind, link target or content hash: equal before and after
// means nothing was touched.
inline QByteArray treeHash(const QString &dir)
{
    QStringList entries;
    QDirIterator it(dir, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
        QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info(it.next());
        QString entry = info.filePath().mid(dir.size());
        if (info.isSymLink())
            entry += QStringLiteral(" -> ") + info.symLinkTarget();
        else if (info.isFile())
            entry += u' '
                + QString::fromLatin1(
                    QCryptographicHash::hash(readFile(info.filePath()), QCryptographicHash::Sha256)
                        .toHex());
        entries.append(entry);
    }
    entries.sort();
    return entries.join(u'\n').toUtf8();
}

// A release tree as the release job packs it: bin/ with both programs (here scripts) and
// share/plasma-ambient/ with the installer, its templates and BUILD_INFO. The service's
// --self-check exits with the value of the environment variable `selfCheck` (0 when unset).
inline QString makeReleaseTree(const QString &dir, const QString &version, const QString &selfCheck,
    const QString &qt = QStringLiteral("6.8.3"), const QString &arch = QStringLiteral("x86_64"))
{
    const QString share = dir + QStringLiteral("/share/plasma-ambient");
    writeFile(dir + QStringLiteral("/bin/plasma-ambient-service"),
        "#!/bin/sh\necho \"service " + version.toUtf8() + " $*\" >>\"$STUB_LOG\"\nexit \"${"
            + selfCheck.toUtf8() + ":-0}\"\n",
        true);
    writeFile(dir + QStringLiteral("/bin/plasma-ambient"),
        "#!/bin/sh\necho \"cli " + version.toUtf8() + " $*\" >>\"$STUB_LOG\"\n", true);
    writeFile(share + QStringLiteral("/BUILD_INFO"),
        "version=" + version.toUtf8() + "\nqt=" + qt.toUtf8() + "\narch=" + arch.toUtf8() + "\n");
    for (const QString &script :
        { QStringLiteral("install.sh"), QStringLiteral("get.sh"), QStringLiteral("fits.awk"),
            QStringLiteral("services.json.in"), QStringLiteral("capabilities.toml") })
        QFile::copy(sourceDir() + QStringLiteral("/packaging/") + script, share + u'/' + script);
    for (const QString &sub :
        { QStringLiteral("systemd"), QStringLiteral("dbus"), QStringLiteral("applications") }) {
        const QDir from(sourceDir() + QStringLiteral("/packaging/") + sub);
        QDir().mkpath(share + u'/' + sub);
        for (const QString &file : from.entryList(QDir::Files))
            QFile::copy(from.filePath(file), share + u'/' + sub + u'/' + file);
    }
    return share + QStringLiteral("/install.sh");
}

class StubHome {
public:
    // `withoutStubs`: stubs left out of PATH (no cmake on this television).
    explicit StubHome(const QStringList &withoutStubs = { })
    {
        QDir().mkpath(home());
        QDir().mkpath(pathDir());
        QDir().mkpath(root() + QStringLiteral("/tmp"));
        static const QStringList tools { QStringLiteral("sh"), QStringLiteral("cat"),
            QStringLiteral("cp"), QStringLiteral("mv"), QStringLiteral("ln"), QStringLiteral("rm"),
            QStringLiteral("mkdir"), QStringLiteral("readlink"), QStringLiteral("sed"),
            QStringLiteral("tr"), QStringLiteral("head"), QStringLiteral("tail"),
            QStringLiteral("grep"), QStringLiteral("dirname"), QStringLiteral("mktemp"),
            QStringLiteral("tar"), QStringLiteral("gzip"), QStringLiteral("sha256sum"),
            QStringLiteral("nproc"), QStringLiteral("awk"), QStringLiteral("od"),
            QStringLiteral("nice"), QStringLiteral("date") };
        for (const QString &tool : tools) {
            const QString real = QStandardPaths::findExecutable(tool);
            if (!real.isEmpty())
                QFile::link(real, pathDir() + u'/' + tool);
        }
        const QDir stubs(sourceDir() + QStringLiteral("/tests/fixtures/stubs"));
        for (const QString &stub : stubs.entryList(QDir::Files)) {
            if (!withoutStubs.contains(stub))
                QFile::link(stubs.filePath(stub), pathDir() + u'/' + stub);
        }
        env.insert(QStringLiteral("HOME"), home());
        env.insert(QStringLiteral("PATH"), pathDir());
        env.insert(QStringLiteral("TMPDIR"), root() + QStringLiteral("/tmp"));
        env.insert(QStringLiteral("STUB_LOG"), logPath());
        env.insert(QStringLiteral("STUB_QT"), QStringLiteral("6.11.1"));
        env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
        // No library of the computer the tests run on.
        env.insert(QStringLiteral("BIGSCREEN_SUITE_LIBDIRS"), root() + QStringLiteral("/tmp"));
        writeFile(logPath(), QByteArray());
    }

    QString root() const { return m_dir.path(); }
    QString home() const { return root() + QStringLiteral("/home"); }
    QString pathDir() const { return root() + QStringLiteral("/path"); }
    QString logPath() const { return root() + QStringLiteral("/stub.log"); }
    QString data() const { return home() + QStringLiteral("/.local/share/plasma-ambient"); }
    QString units() const { return home() + QStringLiteral("/.config/systemd/user"); }

    QStringList log() const
    {
        return QString::fromUtf8(readFile(logPath())).split(u'\n', Qt::SkipEmptyParts);
    }
    bool logged(const QString &prefix) const
    {
        for (const QString &line : log()) {
            if (line.startsWith(prefix))
                return true;
        }
        return false;
    }
    void clearLog() { writeFile(logPath(), QByteArray()); }

    // Runs `sh script arguments` (or `sh` reading `input` when script is empty).
    ScriptResult run(const QString &script, const QStringList &arguments = { },
        const QProcessEnvironment &extra = { }, const QByteArray &input = { }) const
    {
        QProcessEnvironment environment = env;
        for (const QString &key : extra.keys())
            environment.insert(key, extra.value(key));
        QProcess process;
        process.setProcessEnvironment(environment);
        process.setWorkingDirectory(home());
        process.start(pathDir() + QStringLiteral("/sh"),
            script.isEmpty()
                ? QStringList { QStringLiteral("-s"), QStringLiteral("--") } + arguments
                : QStringList { script } + arguments);
        if (!input.isEmpty())
            process.write(input);
        process.closeWriteChannel();
        ScriptResult result;
        if (!process.waitForFinished(120000)) {
            process.kill();
            process.waitForFinished();
            return result;
        }
        result.exitCode = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
        result.out = QString::fromUtf8(process.readAllStandardOutput());
        result.err = QString::fromUtf8(process.readAllStandardError());
        return result;
    }

    QProcessEnvironment env;

private:
    QTemporaryDir m_dir;
};

} // namespace fake
