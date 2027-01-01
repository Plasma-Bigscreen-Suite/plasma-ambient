#include "suiteservice.h"

#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

class TestSuiteService : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void readsWhatTheSuitePrints()
    {
        const SuiteUnit unit = parseSuiteUnit(0, R"({"name": "plasma-ambient.service",
            "load": "loaded", "active": "waiting", "enabled": true, "backend": "xdg-supervisor"})");
        QVERIFY(unit.installed && !unit.missing);
        QVERIFY(unit.enabled);
        QCOMPARE(unit.active, u"waiting"_s);
    }

    void knownAndUnknownAreOnlyWhatTheSuiteSaysTwice()
    {
        const QByteArray loaded = R"({"load": "loaded", "active": "inactive"})";
        const QByteArray missing = R"({"load": "not-found", "active": "inactive"})";
        QVERIFY(parseSuiteUnit(3, loaded).installed);
        QVERIFY(parseSuiteUnit(4, missing).missing && !parseSuiteUnit(4, missing).installed);
        // It failed, was stopped, or printed something else: neither of the two.
        for (const auto &[code, printed] : { std::pair(1, loaded), std::pair(-1, loaded),
                 std::pair(4, loaded), std::pair(0, missing), std::pair(-1, missing),
                 std::pair(0, ""_ba), std::pair(4, "not JSON"_ba), std::pair(4, "[]"_ba),
                 std::pair(0, R"({"load": "unknown"})"_ba) }) {
            const SuiteUnit unit = parseSuiteUnit(code, printed);
            QVERIFY2(!unit.installed && !unit.missing, printed.constData());
        }
    }

    void theInstallerWritesDownWhenNobodyRunsIt()
    {
        QVERIFY(startedByHand(R"({"schema": 1, "backend":"none", "services": []})"));
        for (const QByteArray &json : { R"({"backend": "suite"})"_ba, "{}"_ba, ""_ba, "none"_ba })
            QVERIFY(!startedByHand(json));
    }

    void theCommandIsWhereTheSuitePutsIt()
    {
        QCOMPARE(suiteCommand(), QDir::homePath() + u"/.local/bin/bigscreen-suite"_s);
    }
};

QTEST_GUILESS_MAIN(TestSuiteService)
#include "test_suiteservice.moc"
