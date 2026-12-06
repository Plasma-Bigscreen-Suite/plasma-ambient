#include "commands.h"

#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {
Request request(const QString &command, const QJsonObject &arguments = { })
{
    return { u"id"_s, command, arguments };
}
} // namespace

class TestCommands : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void listsTheCommands()
    {
        QCOMPARE(commandNames(),
            (QStringList { u"start"_s, u"stop"_s, u"next"_s, u"configure"_s, u"get_state"_s }));
    }

    void checksArguments()
    {
        QVERIFY(checkCommand(request(u"start"_s)).ok);
        QVERIFY(checkCommand(request(u"start"_s, { { u"reason"_s, u"home_assistant"_s } })).ok);
        QVERIFY(checkCommand(request(u"stop"_s)).ok);
        QVERIFY(checkCommand(request(u"get_state"_s)).ok);
        QVERIFY(checkCommand(request(u"configure"_s, { { u"anything"_s, 1 } })).ok);

        const CommandCheck unknown = checkCommand(request(u"reboot"_s));
        QVERIFY(!unknown.ok);
        QCOMPARE(unknown.error, Error::Unsupported);
        for (const QJsonValue &reason : { QJsonValue(u"Remote"_s), QJsonValue(u""_s),
                 QJsonValue(QString(33, u'a')), QJsonValue(3) }) {
            const CommandCheck bad = checkCommand(request(u"start"_s, { { u"reason"_s, reason } }));
            QVERIFY(!bad.ok);
            QCOMPARE(bad.error, Error::InvalidRequest);
        }
        const CommandCheck extra = checkCommand(request(u"next"_s, { { u"force"_s, true } }));
        QVERIFY(!extra.ok);
        QCOMPARE(extra.message, u"unknown argument: force"_s);
        QVERIFY(!checkCommand(request(u"start"_s, { { u"reason"_s, u"x"_s }, { u"y"_s, 1 } })).ok);
    }

    void redactsUrls()
    {
        QCOMPARE(redactUrl(u"https://user:pw@photos.example:2283/api/assets/abc?key=secret"_s),
            u"https://photos.example:2283/…"_s);
        QCOMPARE(redactUrl(u"http://h/x"_s), u"http://h/…"_s);
        QCOMPARE(redactUrl(u"not a url"_s), u"<address>"_s);
    }

    void comparesVersions()
    {
        QVERIFY(!parseVersion(u"1.2"_s).valid());
        QVERIFY(!parseVersion(u"latest"_s).valid());
        const Version v = parseVersion(u"v1.2.3"_s);
        QCOMPARE(v.major, 1);
        QCOMPARE(v.minor, 2);
        QCOMPARE(v.patch, 3);
        QVERIFY(parseVersion(u"0.0.0-dev"_s).valid());
        QVERIFY(isNewer(parseVersion(u"2.0.0"_s), parseVersion(u"1.9.9"_s)));
        QVERIFY(isNewer(parseVersion(u"1.3.0"_s), parseVersion(u"1.2.9"_s)));
        QVERIFY(isNewer(parseVersion(u"1.2.4"_s), parseVersion(u"1.2.3"_s)));
        QVERIFY(!isNewer(parseVersion(u"1.2.3"_s), parseVersion(u"1.2.3"_s)));
        QVERIFY(!isNewer(parseVersion(u"1.2.2"_s), parseVersion(u"1.2.3"_s)));
        QVERIFY(!isNewer(parseVersion(u"1.1.9"_s), parseVersion(u"1.2.0"_s)));
        QVERIFY(!isNewer(parseVersion(u"0.9.9"_s), parseVersion(u"1.0.0"_s)));
        QVERIFY(!isNewer(parseVersion(u"x"_s), parseVersion(u"1.0.0"_s)));
        QVERIFY(!isNewer(parseVersion(u"1.0.0"_s), parseVersion(u"x"_s)));
    }
};

QTEST_GUILESS_MAIN(TestCommands)
#include "test_commands.moc"
