#include "updaterecord.h"

#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

class TestUpdateRecord : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void roundTrips()
    {
        const UpdateRecord record { u"2026-12-06T04:51:00Z"_s,
            u"v0.3.0 is staged, waiting until nothing is showing"_s, u"v0.3.0"_s,
            QString::fromLatin1(kWaitReason) };
        QCOMPARE(parseUpdateRecord(updateRecordToJson(record)), record);
    }

    void unreadableIsEmpty()
    {
        QCOMPARE(parseUpdateRecord("not json"), UpdateRecord());
        QCOMPARE(parseUpdateRecord("[1]"), UpdateRecord());
        // A staged value that is not a release tag is dropped with its reason.
        const UpdateRecord odd = parseUpdateRecord(
            R"({"checked":"x","result":"y","staged":"../../etc","reason":"z"})");
        QCOMPARE(odd, (UpdateRecord { u"x"_s, u"y"_s, QString(), QString() }));
        QCOMPARE(parseUpdateRecord(R"({"staged":"0.3.0"})").staged, QString());
    }

    void waitsOnlyForNewerReleasesThatDidNotFail()
    {
        UpdateRecord record;
        QCOMPARE(waitingRelease(record, u"0.2.0"_s, { }), QString());
        record.staged = u"v0.3.0"_s;
        QCOMPARE(waitingRelease(record, u"0.2.0"_s, { }), u"v0.3.0"_s);
        QCOMPARE(waitingRelease(record, u"0.3.0"_s, { }), QString()); // installed since
        QCOMPARE(waitingRelease(record, u"0.4.0"_s, { }), QString());
        QCOMPARE(waitingRelease(record, u"0.2.0"_s, { u"v0.3.0"_s }), QString());
        QCOMPARE(waitingRelease(record, u"0.0.0-dev"_s, { }), u"v0.3.0"_s);
        QCOMPARE(waitingRelease(record, u"dev"_s, { }), QString());
    }
};

QTEST_GUILESS_MAIN(TestUpdateRecord)
#include "test_updaterecord.moc"
