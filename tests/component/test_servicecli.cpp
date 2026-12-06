// The service binary as a child process on the test's private bus, with a private home.
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

#include <csignal>

using namespace Qt::StringLiterals;

namespace {

struct Run {
    int code = -1;
    QString out;
    QString err;
};

const QString binary = QStringLiteral(AMBIENT_BINARY_DIR "/src/service/plasma-ambient-service");

void privateHome(QProcess &process, const QTemporaryDir &home)
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(u"HOME"_s, home.path());
    env.insert(u"XDG_CONFIG_HOME"_s, home.filePath(u"config"_s));
    env.insert(u"XDG_CACHE_HOME"_s, home.filePath(u"cache"_s));
    env.insert(u"XDG_STATE_HOME"_s, home.filePath(u"state"_s));
    process.setProcessEnvironment(env);
}

Run service(const QStringList &arguments)
{
    QTemporaryDir home;
    QProcess process;
    privateHome(process, home);
    process.start(binary, arguments);
    process.waitForFinished(30000);
    return { process.exitCode(), QString::fromUtf8(process.readAllStandardOutput()),
        QString::fromUtf8(process.readAllStandardError()) };
}

} // namespace

class TestServiceCli : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void printsTheVersion()
    {
        const Run run = service({ u"--version"_s });
        QCOMPARE(run.code, 0);
        QCOMPARE(run.out, QStringLiteral("plasma-ambient-service " AMBIENT_VERSION "\n"));
    }

    void selfCheckPasses()
    {
        const Run run = service({ u"--self-check"_s });
        QCOMPARE(run.code, 0);
        QVERIFY2(
            run.out.startsWith(QStringLiteral("plasma-ambient-service " AMBIENT_VERSION ", Qt ")),
            qPrintable(run.out));
    }

    void screenshotsEveryPageOffscreen()
    {
        // AMBIENT_SCREENSHOTS keeps them (the television's build directory looks at them).
        QTemporaryDir temp;
        const QString kept = qEnvironmentVariable("AMBIENT_SCREENSHOTS");
        const QString directory = kept.isEmpty() ? temp.filePath(u"shots"_s) : kept;
        const Run run = service({ u"--screenshot"_s, directory });
        QCOMPARE(run.code, 0);
        const QStringList files = run.out.split(u'\n', Qt::SkipEmptyParts);
        QCOMPARE(files.size(), 11);
        for (const QString &file : files) {
            const QImage image(file);
            QCOMPARE(image.size(), QSize(1920, 1080));
        }
        QVERIFY(files.first().endsWith(u"/01-section-general.png"_s));
        // A directory that cannot be made: nothing is written.
        QFile blocker(temp.filePath(u"file"_s));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        QCOMPARE(service({ u"--screenshot"_s, temp.filePath(u"file/shots"_s) }).code, 1);
    }

    void probeNeedsWayland()
    {
        const Run run = service({ u"--probe-idle"_s, u"2"_s });
        QCOMPARE(run.code, 1);
        QCOMPARE(run.out, u"probe-idle: needs a Wayland session, platform is offscreen\n"_s);
    }

    void badArgumentsAreUsage_data()
    {
        QTest::addColumn<QStringList>("arguments");
        QTest::newRow("unknown") << QStringList { u"--nope"_s };
        QTest::newRow("two") << QStringList { u"--version"_s, u"x"_s };
        QTest::newRow("not a number") << QStringList { u"--probe-idle"_s, u"x"_s };
        QTest::newRow("zero") << QStringList { u"--probe-idle"_s, u"0"_s };
        QTest::newRow("too long") << QStringList { u"--probe-idle"_s, u"3601"_s };
    }
    void badArgumentsAreUsage()
    {
        QFETCH(QStringList, arguments);
        const Run run = service(arguments);
        QCOMPARE(run.code, 2);
        QVERIFY(run.err.startsWith(u"usage: plasma-ambient-service"_s));
    }

    void sigtermExitsCleanly()
    {
        QTemporaryDir home;
        QProcess process;
        privateHome(process, home);
        process.start(binary, { });
        QVERIFY(process.waitForStarted());
        auto *bus = QDBusConnection::sessionBus().interface();
        QTRY_VERIFY_WITH_TIMEOUT(bus->isServiceRegistered(u"org.bigscreen.Ambient"_s), 10000);

        // A second copy finds the name taken.
        const Run second = service({ });
        QCOMPARE(second.code, 3);
        QVERIFY(second.err.contains(u"already owned"_s));

        ::kill(static_cast<pid_t>(process.processId()), SIGTERM);
        QVERIFY(process.waitForFinished(10000));
        QCOMPARE(process.exitStatus(), QProcess::NormalExit);
        QCOMPARE(process.exitCode(), 0);
        QVERIFY(!bus->isServiceRegistered(u"org.bigscreen.Ambient"_s));
    }
};

QTEST_GUILESS_MAIN(TestServiceCli)
#include "test_servicecli.moc"
