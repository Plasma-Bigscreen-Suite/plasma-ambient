#include "cli.h"
#include "cliargs.h"
#include "fakeambient.h"

#include <QProcess>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

struct Result {
    int code = -1;
    QString out;
    QString err;
    int updates = 0;
};

Result run(const QStringList &arguments)
{
    Result result;
    QTextStream out(&result.out);
    QTextStream err(&result.err);
    result.code = runCli(arguments, QDBusConnection::sessionBus(), out, err,
        [&result](QTextStream &, QTextStream &) {
            ++result.updates;
            return 0;
        });
    out.flush();
    err.flush();
    return result;
}

} // namespace

class TestCli : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void eachCommandSendsOneRequestWithAFreshId_data()
    {
        QTest::addColumn<QStringList>("arguments");
        QTest::addColumn<QString>("request");
        QTest::newRow("start") << QStringList { u"start"_s } << uR"({"command":"start"})"_s;
        QTest::newRow("start reason") << QStringList { u"start"_s, u"--reason"_s, u"remote"_s }
                                      << uR"({"command":"start","reason":"remote"})"_s;
        QTest::newRow("stop") << QStringList { u"stop"_s } << uR"({"command":"stop"})"_s;
        QTest::newRow("next") << QStringList { u"next"_s } << uR"({"command":"next"})"_s;
        QTest::newRow("state") << QStringList { u"state"_s } << uR"({"command":"get_state"})"_s;
        QTest::newRow("configure")
            << QStringList { u"configure"_s, u"interval=60"_s, u"show_clock=false"_s }
            << uR"({"command":"configure","interval":60,"show_clock":false})"_s;
        QTest::newRow("link") << QStringList { u"plasma-ambient://configure?interval=60"_s }
                              << uR"({"command":"configure","interval":60})"_s;
    }

    void eachCommandSendsOneRequestWithAFreshId()
    {
        QFETCH(QStringList, arguments);
        QFETCH(QString, request);
        fake::FakeAmbient ambient;
        QVERIFY(ambient.publish());
        QCOMPARE(run(arguments).code, kCliOk);
        QCOMPARE(run(arguments).code, kCliOk);
        QCOMPARE(ambient.requests.size(), 2);
        QJsonObject first = ambient.requests[0];
        const QString id = first.take(u"id"_s).toString();
        QCOMPARE(first, QJsonDocument::fromJson(request.toUtf8()).object());
        QVERIFY(QRegularExpression(u"^[A-Za-z0-9_.:-]{1,128}$"_s).match(id).hasMatch());
        QVERIFY(id != ambient.requests[1].value(u"id"_s).toString());
    }

    void printsReplyJson()
    {
        fake::FakeAmbient ambient;
        ambient.answer
            = { { u"ok"_s, true }, { u"result"_s, QJsonObject { { u"state"_s, u"idle"_s } } } };
        QVERIFY(ambient.publish());
        const Result result = run({ u"state"_s });
        QCOMPARE(result.code, kCliOk);
        const QJsonObject printed = QJsonDocument::fromJson(result.out.toUtf8()).object();
        QCOMPARE(printed.value(u"result"_s).toObject().value(u"state"_s).toString(), u"idle"_s);
        QVERIFY(result.out.endsWith(u'\n'));
        QVERIFY(result.err.isEmpty());
    }

    void stateSaysThatTheReleaseWasBuiltHere()
    {
        QTemporaryDir data;
        const QByteArray before = qgetenv("XDG_DATA_HOME");
        const auto restore = qScopeGuard([before] {
            before.isNull() ? qunsetenv("XDG_DATA_HOME") : qputenv("XDG_DATA_HOME", before);
        });
        qputenv("XDG_DATA_HOME", data.path().toUtf8());
        const QString folder
            = data.filePath(u"plasma-ambient/releases/1.2.3/share/plasma-ambient"_s);
        QVERIFY(QDir().mkpath(folder));
        QFile why(folder + u"/BUILT_HERE"_s);
        QVERIFY(why.open(QIODevice::WriteOnly));
        why.write("they do not fit this system: x\n");
        why.close();
        fake::FakeAmbient ambient;
        QVERIFY(ambient.publish());
        const auto built = [&ambient](const QString &version, const QStringList &arguments) {
            ambient.answer
                = { { u"ok"_s, true }, { u"result"_s, QJsonObject { { u"version"_s, version } } } };
            const Result result = run(arguments);
            return QJsonDocument::fromJson(result.out.toUtf8())["result"_L1]["built_here"_L1]
                .toString();
        };
        QCOMPARE(built(u"1.2.3"_s, { u"state"_s }), u"they do not fit this system: x"_s);
        QCOMPARE(built(u"1.2.4"_s, { u"state"_s }), QString());
        QCOMPARE(built(u"1.2.3"_s, { u"stop"_s }), QString());
    }

    void errorReplyExitsOne()
    {
        fake::FakeAmbient ambient;
        ambient.answer = { { u"ok"_s, false },
            { u"error"_s,
                QJsonObject { { u"code"_s, u"locked"_s }, { u"message"_s, u"locked"_s } } } };
        QVERIFY(ambient.publish());
        const Result result = run({ u"start"_s });
        QCOMPARE(result.code, kCliErrorReply);
        QVERIFY(result.out.contains(u"locked"_s));
    }

    void noServiceExitsThree()
    {
        Result result = run({ u"stop"_s });
        QCOMPARE(result.code, kCliUnreachable);
        QVERIFY(result.err.contains(u"did not answer"_s));
        result = run({ u"settings"_s });
        QCOMPARE(result.code, kCliUnreachable);
    }

    void usageErrorsExitTwoAndCallNothing_data()
    {
        QTest::addColumn<QStringList>("arguments");
        QTest::newRow("nothing") << QStringList();
        QTest::newRow("unknown") << QStringList { u"dance"_s };
        QTest::newRow("bad bool") << QStringList { u"configure"_s, u"show_clock=yes"_s };
        QTest::newRow("file-only key")
            << QStringList { u"configure"_s, u"idle_source=input_only"_s };
        QTest::newRow("start extra") << QStringList { u"start"_s, u"now"_s };
    }

    void usageErrorsExitTwoAndCallNothing()
    {
        QFETCH(QStringList, arguments);
        fake::FakeAmbient ambient;
        QVERIFY(ambient.publish());
        const Result result = run(arguments);
        QCOMPARE(result.code, kCliUsage);
        QVERIFY(result.err.startsWith(u"plasma-ambient: "_s));
        QVERIFY(result.err.contains(usage()));
        QTest::qWait(50);
        QVERIFY(ambient.requests.isEmpty());
    }

    void linkCannotCarryUnknownArguments()
    {
        fake::FakeAmbient ambient;
        QVERIFY(ambient.publish());
        for (const QString &link : { u"plasma-ambient://start?command=stop"_s,
                 u"plasma-ambient://configure?idle_source=input_only"_s,
                 u"plasma-ambient://get_state"_s, u"plasma-ambient://start#x"_s,
                 u"plasma-ambient://start?id=x"_s }) {
            QCOMPARE(run({ link }).code, kCliUsage);
        }
        QVERIFY(ambient.requests.isEmpty());
    }

    void settingsCallsOpenSettings()
    {
        fake::FakeAmbient ambient;
        QVERIFY(ambient.publish());
        QCOMPARE(run({ u"settings"_s }).code, kCliOk);
        QCOMPARE(ambient.openSettings, 1);
        QVERIFY(ambient.requests.isEmpty());
    }

    void settingsWhileLockedSaysSo()
    {
        fake::FakeAmbient ambient;
        ambient.locked = true;
        QVERIFY(ambient.publish());
        const Result result = run({ u"settings"_s });
        QCOMPARE(result.code, kCliErrorReply);
        QCOMPARE(result.err, u"plasma-ambient: the session is locked\n"_s);
        QCOMPARE(ambient.openSettings, 0);
    }

    void versionPrints()
    {
        Result result = run({ u"--version"_s });
        QCOMPARE(result.code, kCliOk);
        QCOMPARE(result.out, u"plasma-ambient " AMBIENT_VERSION "\n"_s);
        result = run({ u"--help"_s });
        QCOMPARE(result.code, kCliOk);
        QCOMPARE(result.out, usage());
        result = run({ u"update"_s });
        QCOMPARE(result.updates, 1);
    }

    void theBinaryRuns()
    {
        QProcess process;
        process.start(
            QStringLiteral(AMBIENT_BINARY_DIR "/src/cli/plasma-ambient"), { u"--version"_s });
        QVERIFY(process.waitForFinished(30000));
        QCOMPARE(process.exitCode(), kCliOk);
        QCOMPARE(
            process.readAllStandardOutput(), QByteArray("plasma-ambient " AMBIENT_VERSION "\n"));
        // A development build does not update itself; it touches nothing and reaches no network.
        QTemporaryDir data;
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(u"XDG_DATA_HOME"_s, data.path());
        process.setProcessEnvironment(environment);
        process.start(
            QStringLiteral(AMBIENT_BINARY_DIR "/src/cli/plasma-ambient"), { u"update"_s });
        QVERIFY(process.waitForFinished(30000));
        QCOMPARE(process.exitCode(), kCliOk);
        QVERIFY(process.readAllStandardOutput().contains("does not update itself"));
    }
};

QTEST_GUILESS_MAIN(TestCli)
#include "test_cli.moc"
