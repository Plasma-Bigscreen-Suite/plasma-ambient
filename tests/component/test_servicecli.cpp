// The service binary's own command line, run as a child process.
#include <QProcess>
#include <QtTest>

namespace {

struct Run {
    int code = -1;
    QString out;
    QString err;
};

Run service(const QStringList &arguments)
{
    QProcess process;
    process.start(
        QStringLiteral(AMBIENT_BINARY_DIR "/src/service/plasma-ambient-service"), arguments);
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
        const Run run = service({ QStringLiteral("--version") });
        QCOMPARE(run.code, 0);
        QCOMPARE(run.out, QStringLiteral("plasma-ambient-service " AMBIENT_VERSION "\n"));
    }

    void probeNeedsWayland()
    {
        const Run run = service({ QStringLiteral("--probe-idle"), QStringLiteral("2") });
        QCOMPARE(run.code, 1);
        QCOMPARE(run.out,
            QStringLiteral("probe-idle: needs a Wayland session, platform is offscreen\n"));
    }

    void badArgumentsAreUsage_data()
    {
        QTest::addColumn<QStringList>("arguments");
        QTest::newRow("none") << QStringList { };
        QTest::newRow("unknown") << QStringList { QStringLiteral("--nope") };
        QTest::newRow("not a number")
            << QStringList { QStringLiteral("--probe-idle"), QStringLiteral("x") };
        QTest::newRow("zero") << QStringList { QStringLiteral("--probe-idle"),
            QStringLiteral("0") };
        QTest::newRow("too long") << QStringList { QStringLiteral("--probe-idle"),
            QStringLiteral("3601") };
    }
    void badArgumentsAreUsage()
    {
        QFETCH(QStringList, arguments);
        const Run run = service(arguments);
        QCOMPARE(run.code, 2);
        QVERIFY(run.err.startsWith(QStringLiteral("usage: plasma-ambient-service")));
    }
};

QTEST_GUILESS_MAIN(TestServiceCli)
#include "test_servicecli.moc"
