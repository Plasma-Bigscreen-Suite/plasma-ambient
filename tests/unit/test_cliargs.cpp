#include "cliargs.h"

#include <QJsonArray>
#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;
using Action = Invocation::Action;

namespace {
QJsonObject command(const QString &name)
{
    return { { u"command"_s, name } };
}
} // namespace

class TestCliArgs : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void simpleCommands()
    {
        QCOMPARE(parseCommandLine({ u"stop"_s }).request, command(u"stop"_s));
        QCOMPARE(parseCommandLine({ u"next"_s }).request, command(u"next"_s));
        QCOMPARE(parseCommandLine({ u"state"_s }).request, command(u"get_state"_s));
        QCOMPARE(parseCommandLine({ u"start"_s }).request, command(u"start"_s));
        const Invocation start = parseCommandLine({ u"start"_s, u"--reason"_s, u"remote"_s });
        QCOMPARE(start.action, Action::Execute);
        QCOMPARE(start.request,
            QJsonObject({ { u"command"_s, u"start"_s }, { u"reason"_s, u"remote"_s } }));
        QCOMPARE(parseCommandLine({ u"settings"_s }).action, Action::Settings);
        QCOMPARE(parseCommandLine({ u"update"_s }).action, Action::Update);
        QCOMPARE(parseCommandLine({ u"--version"_s }).action, Action::Version);
        for (const QString &help : { u"--help"_s, u"-h"_s, u"help"_s })
            QCOMPARE(parseCommandLine({ help }).action, Action::Help);
        QVERIFY(usage().contains("configure KEY=VALUE"_L1));
    }

    void refusesWrongCommandLines_data()
    {
        QTest::addColumn<QStringList>("arguments");
        QTest::addColumn<QString>("error");
        QTest::newRow("nothing") << QStringList() << u"no command"_s;
        QTest::newRow("unknown") << QStringList { u"reboot"_s } << u"unknown command"_s;
        QTest::newRow("stop extra") << QStringList { u"stop"_s, u"now"_s } << u"unknown command"_s;
        QTest::newRow("version extra")
            << QStringList { u"--version"_s, u"x"_s } << u"unknown command"_s;
        QTest::newRow("settings extra")
            << QStringList { u"settings"_s, u"x"_s } << u"unknown command"_s;
        QTest::newRow("start bad") << QStringList { u"start"_s, u"remote"_s } << u"--reason"_s;
        QTest::newRow("configure none") << QStringList { u"configure"_s } << u"at least one"_s;
        QTest::newRow("configure no =")
            << QStringList { u"configure"_s, u"interval"_s } << u"key=value"_s;
        QTest::newRow("configure =x") << QStringList { u"configure"_s, u"=5"_s } << u"key=value"_s;
        QTest::newRow("configure twice")
            << QStringList { u"configure"_s, u"interval=5"_s, u"interval=6"_s } << u"twice"_s;
        QTest::newRow("configure id") << QStringList { u"configure"_s, u"id=5"_s } << u"twice"_s;
        QTest::newRow("unknown key")
            << QStringList { u"configure"_s, u"colour=red"_s } << u"unknown setting"_s;
        QTest::newRow("file only")
            << QStringList { u"configure"_s, u"idle_source=input_only"_s } << u"unknown setting"_s;
        QTest::newRow("bool") << QStringList { u"configure"_s, u"enabled=yes"_s }
                              << u"true or false"_s;
        QTest::newRow("int") << QStringList { u"configure"_s, u"interval=5s"_s }
                             << u"whole number"_s;
    }

    void refusesWrongCommandLines()
    {
        QFETCH(QStringList, arguments);
        QFETCH(QString, error);
        const Invocation invocation = parseCommandLine(arguments);
        QCOMPARE(invocation.action, Action::Invalid);
        QVERIFY2(invocation.error.contains(error), qPrintable(invocation.error));
    }

    void configureTypesValues()
    {
        const Invocation invocation = parseCommandLine({ u"configure"_s, u"enabled=false"_s,
            u"interval=60"_s, u"style=pan"_s, u"collection=mountains"_s, u"albums=a,b"_s,
            u"people="_s, u"taken_after=2020-01-02"_s, u"taken_before=none"_s, u"show_music=true"_s,
            u"idle_timeout=-1"_s });
        QCOMPARE(invocation.action, Action::Execute);
        const QJsonObject expected {
            { u"command"_s, u"configure"_s },
            { u"enabled"_s, false },
            { u"interval"_s, 60 },
            { u"style"_s, u"pan"_s },
            { u"collection"_s, u"mountains"_s },
            { u"albums"_s, QJsonArray { u"a"_s, u"b"_s } },
            { u"people"_s, QJsonArray { } },
            { u"taken_after"_s, u"2020-01-02"_s },
            { u"taken_before"_s, QJsonValue::Null },
            { u"show_music"_s, true },
            { u"idle_timeout"_s, -1 },
        };
        QCOMPARE(invocation.request, expected);
        QCOMPARE(
            parseCommandLine({ u"configure"_s, u"taken_after="_s }).request.value("taken_after"_L1),
            QJsonValue(QJsonValue::Null));
    }

    void links()
    {
        QCOMPARE(parseCommandLine({ u"plasma-ambient://stop"_s }).request, command(u"stop"_s));
        QCOMPARE(parseLink(u"plasma-ambient:next"_s).request, command(u"next"_s));
        QCOMPARE(parseLink(u"plasma-ambient://start/"_s).request, command(u"start"_s));
        QCOMPARE(parseLink(u"plasma-ambient://start?reason=remote"_s).request,
            QJsonObject({ { u"command"_s, u"start"_s }, { u"reason"_s, u"remote"_s } }));
        QCOMPARE(parseLink(u"plasma-ambient://configure?interval=60&show_clock=false"_s).request,
            QJsonObject({ { u"command"_s, u"configure"_s }, { u"interval"_s, 60 },
                { u"show_clock"_s, false } }));
    }

    void refusesWrongLinks_data()
    {
        QTest::addColumn<QString>("link");
        QTest::newRow("scheme") << u"http://start"_s;
        QTest::newRow("user") << u"plasma-ambient://me@start"_s;
        QTest::newRow("port") << u"plasma-ambient://start:80"_s;
        QTest::newRow("fragment") << u"plasma-ambient://start#x"_s;
        QTest::newRow("path") << u"plasma-ambient://start/now"_s;
        QTest::newRow("settings") << u"plasma-ambient://settings"_s;
        QTest::newRow("update") << u"plasma-ambient://update"_s;
        QTest::newRow("state") << u"plasma-ambient://get_state"_s;
        QTest::newRow("stop args") << u"plasma-ambient://stop?x=1"_s;
        QTest::newRow("start args") << u"plasma-ambient://start?force=1"_s;
        QTest::newRow("start two") << u"plasma-ambient://start?reason=a&reason=b"_s;
        QTest::newRow("configure empty") << u"plasma-ambient://configure"_s;
        QTest::newRow("configure bad") << u"plasma-ambient://configure?interval=x"_s;
        QTest::newRow("invalid") << u"plasma-ambient://%zz"_s;
    }

    void refusesWrongLinks()
    {
        QFETCH(QString, link);
        QCOMPARE(parseLink(link).action, Action::Invalid);
    }
};

QTEST_GUILESS_MAIN(TestCliArgs)
#include "test_cliargs.moc"
