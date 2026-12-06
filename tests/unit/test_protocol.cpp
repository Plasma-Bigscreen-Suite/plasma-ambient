#include "protocol.h"

#include <QJsonDocument>
#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

class TestProtocol : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void errorCodesAreTheClosedList()
    {
        const QStringList codes
            = { u"invalid_request"_s, u"unsupported"_s, u"not_ready"_s, u"not_found"_s, u"busy"_s,
                  u"unavailable"_s, u"locked"_s, u"untrusted"_s, u"timeout"_s, u"internal"_s };
        for (int i = 0; i <= static_cast<int>(Error::Internal); ++i)
            QCOMPARE(errorCode(static_cast<Error>(i)), codes[i]);
    }

    void parsesAWellFormedRequest()
    {
        const ParsedRequest parsed
            = parseRequest(R"({"id":"a1","command":"start","reason":"remote"})");
        QVERIFY(parsed.ok);
        QCOMPARE(parsed.request.id, u"a1"_s);
        QCOMPARE(parsed.request.command, u"start"_s);
        QCOMPARE(parsed.request.arguments, QJsonObject({ { u"reason"_s, u"remote"_s } }));
    }

    void refusesMalformedRequests_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<QString>("id");
        QTest::addColumn<QString>("message");
        QTest::newRow("not json") << QByteArray("{nope") << QString() << u"not a JSON object"_s;
        QTest::newRow("array") << QByteArray("[1]") << QString() << u"not a JSON object"_s;
        QTest::newRow("no id") << QByteArray(R"({"command":"stop"})") << QString() << u"id must"_s;
        QTest::newRow("number id")
            << QByteArray(R"({"id":3,"command":"stop"})") << QString() << u"id must"_s;
        QTest::newRow("empty id") << QByteArray(R"({"id":"","command":"stop"})") << QString()
                                  << u"id must"_s;
        QTest::newRow("long id") << QByteArray(R"({"id":")" + QByteArray(129, 'x') + R"("})")
                                 << QString() << u"id must"_s;
        QTest::newRow("no command") << QByteArray(R"({"id":"x"})") << u"x"_s << u"command must"_s;
        QTest::newRow("empty command")
            << QByteArray(R"({"id":"x","command":""})") << u"x"_s << u"command must"_s;
        QTest::newRow("number command")
            << QByteArray(R"({"id":"x","command":1})") << u"x"_s << u"command must"_s;
        QTest::newRow("too large")
            << QByteArray(R"({"id":"x","pad":")" + QByteArray(17000, 'a') + R"("})") << QString()
            << u"16 KiB"_s;
    }

    void refusesMalformedRequests()
    {
        QFETCH(QByteArray, text);
        QFETCH(QString, id);
        QFETCH(QString, message);
        const ParsedRequest parsed = parseRequest(text);
        QVERIFY(!parsed.ok);
        QCOMPARE(parsed.error, Error::InvalidRequest);
        QCOMPARE(parsed.request.id, id);
        QVERIFY2(parsed.message.contains(message), qPrintable(parsed.message));
    }

    void refusesControlCharactersInAnyText_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<QString>("id");
        QTest::newRow("id") << QByteArray(R"({"id":"a\nb","command":"stop"})") << QString();
        QTest::newRow("command") << QByteArray(R"({"id":"x","command":"st\u0007op"})") << u"x"_s;
        QTest::newRow("argument") << QByteArray(R"({"id":"x","command":"start","reason":"a\tb"})")
                                  << u"x"_s;
        QTest::newRow("nested list")
            << QByteArray(R"({"id":"x","command":"c","l":[1,"\u0000"]})") << u"x"_s;
        QTest::newRow("nested key")
            << QByteArray(R"({"id":"x","command":"c","o":{"\r":1}})") << u"x"_s;
        QTest::newRow("nested value")
            << QByteArray(R"({"id":"x","command":"c","o":{"k":["\u001f"]}})") << u"x"_s;
    }

    void refusesControlCharactersInAnyText()
    {
        QFETCH(QByteArray, text);
        QFETCH(QString, id);
        const ParsedRequest parsed = parseRequest(text);
        QVERIFY(!parsed.ok);
        QCOMPARE(parsed.error, Error::InvalidRequest);
        QCOMPARE(parsed.request.id, id);
    }

    void acceptsOrdinaryNestedText()
    {
        QVERIFY(parseRequest(R"({"id":"x","command":"c","o":{"k":["é ü",true]},"n":null})").ok);
    }

    void idOf128CharactersIsAccepted()
    {
        const QByteArray id(128, 'y');
        QVERIFY(parseRequest(R"({"id":")" + id + R"(","command":"stop"})").ok);
    }

    void repliesAreCompactJson()
    {
        const QJsonObject ok = QJsonDocument::fromJson(okReply(u"i"_s, { { u"a"_s, 1 } })).object();
        QCOMPARE(ok,
            QJsonObject({ { u"id"_s, u"i"_s }, { u"ok"_s, true },
                { u"result"_s, QJsonObject { { u"a"_s, 1 } } } }));
        const QByteArray text = errorReply(QString(), Error::Locked, u"the session is locked"_s);
        QVERIFY(!text.contains('\n'));
        QCOMPARE(QJsonDocument::fromJson(text).object(),
            QJsonObject({ { u"id"_s, u""_s }, { u"ok"_s, false },
                { u"error"_s,
                    QJsonObject { { u"code"_s, u"locked"_s },
                        { u"message"_s, u"the session is locked"_s } } } }));
    }

    void replyCacheKeepsTheFirstReplyAndForgetsTheOldest()
    {
        ReplyCache cache(2);
        QVERIFY(!cache.contains(u"a"_s));
        cache.insert(u"a"_s, "1");
        cache.insert(u"a"_s, "changed");
        QCOMPARE(cache.reply(u"a"_s), QByteArray("1"));
        cache.insert(u"b"_s, "2");
        cache.insert(u"c"_s, "3");
        QVERIFY(!cache.contains(u"a"_s));
        QVERIFY(cache.contains(u"b"_s));
        QCOMPARE(cache.reply(u"c"_s), QByteArray("3"));
        QCOMPARE(cache.reply(u"a"_s), QByteArray());
    }

    void replyCacheDefaultsTo128()
    {
        ReplyCache cache;
        for (int i = 0; i < 129; ++i)
            cache.insert(QString::number(i), "r");
        QVERIFY(!cache.contains(u"0"_s));
        QVERIFY(cache.contains(u"1"_s));
        QVERIFY(cache.contains(u"128"_s));
    }
};

QTEST_GUILESS_MAIN(TestProtocol)
#include "test_protocol.moc"
