#include "suiteservice.h"

#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

class TestSuiteService : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void readsWhatTheSuitePrints()
    {
        const SuiteUnit unit = parseSuiteUnit(R"({"name": "plasma-ambient.service",
            "load": "loaded", "active": "waiting", "enabled": true, "backend": "xdg-supervisor"})");
        QVERIFY(unit.installed);
        QVERIFY(unit.enabled);
        QCOMPARE(unit.active, u"waiting"_s);
    }

    void anythingElseIsNotInstalled()
    {
        for (const QByteArray &printed :
            { ""_ba, "not JSON"_ba, "[]"_ba, R"({"load": "not-found", "enabled": false})"_ba })
            QVERIFY(!parseSuiteUnit(printed).installed);
    }

    void theCommandIsWhereTheSuitePutsIt()
    {
        QCOMPARE(suiteCommand(), QDir::homePath() + u"/.local/bin/bigscreen-suite"_s);
    }
};

QTEST_GUILESS_MAIN(TestSuiteService)
#include "test_suiteservice.moc"
