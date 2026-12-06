#include "licence.h"

#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

class TestLicence : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void allowList_data()
    {
        QTest::addColumn<QString>("shortName");
        QTest::addColumn<QString>("code");
        QTest::addColumn<bool>("allowed");
        QTest::addColumn<QString>("name");
        QTest::newRow("cc by-sa 4")
            << u"CC BY-SA 4.0"_s << u"cc-by-sa-4.0"_s << true << u"CC BY-SA 4.0"_s;
        QTest::newRow("cc by 2") << u"CC BY 2.0"_s << u""_s << true << u"CC BY 2.0"_s;
        QTest::newRow("ported") << u"CC BY-SA 3.0 de"_s << u""_s << true << u"CC BY-SA 3.0"_s;
        QTest::newRow("lowercase dash") << u"cc-by-sa-2.5"_s << u""_s << true << u"CC BY-SA 2.5"_s;
        QTest::newRow("public domain")
            << u"Public domain"_s << u"pd"_s << true << u"Public domain"_s;
        QTest::newRow("pd template") << u"PD-USGov"_s << u""_s << true << u"Public domain"_s;
        QTest::newRow("pd short") << u"PD"_s << u""_s << true << u"Public domain"_s;
        QTest::newRow("cc0") << u"CC0"_s << u"cc0"_s << true << u"CC0"_s;
        QTest::newRow("cc0 1.0") << u"CC0 1.0"_s << u""_s << true << u"CC0"_s;
        QTest::newRow("cc-zero") << u"cc-zero"_s << u""_s << true << u"CC0"_s;
        QTest::newRow("nc") << u"CC BY-NC-SA 4.0"_s << u"cc-by-nc-sa-4.0"_s << false << u""_s;
        QTest::newRow("nd") << u"CC BY-ND 2.0"_s << u""_s << false << u""_s;
        QTest::newRow("gfdl") << u"GFDL"_s << u"cc-by-sa-3.0"_s << false << u""_s;
        QTest::newRow("code only by-sa")
            << u""_s << u"cc-by-sa-3.0-de"_s << true << u"CC BY-SA 3.0"_s;
        QTest::newRow("code only pd") << u" "_s << u"PD-old"_s << true << u"Public domain"_s;
        QTest::newRow("code only text")
            << u""_s << u"public domain"_s << true << u"Public domain"_s;
        QTest::newRow("code only cc0") << u""_s << u"cc0"_s << true << u"CC0"_s;
        QTest::newRow("code only zero") << u""_s << u"cc-zero"_s << true << u"CC0"_s;
        QTest::newRow("code only cc0-1.0") << u""_s << u"cc0-1.0"_s << true << u"CC0"_s;
        QTest::newRow("code unknown") << u""_s << u"fal"_s << false << u""_s;
        QTest::newRow("nothing") << u""_s << u""_s << false << u""_s;
    }

    void allowList()
    {
        QFETCH(QString, shortName);
        QFETCH(QString, code);
        QFETCH(bool, allowed);
        QFETCH(QString, name);
        const Licence licence = checkLicence(shortName, code);
        QCOMPARE(licence.allowed, allowed);
        QCOMPARE(licence.name, name);
    }

    void htmlBecomesPlainText_data()
    {
        QTest::addColumn<QString>("html");
        QTest::addColumn<QString>("text");
        QTest::newRow("link")
            << uR"(<a href="//commons.wikimedia.org/wiki/User:Myrabella" title="x">Myrabella</a>)"_s
            << u"Myrabella"_s;
        QTest::newRow("entities") << u"Tom &amp; Jerry &lt;3 &quot;q&quot; &apos;a&apos;&nbsp;b"_s
                                  << u"Tom & Jerry <3 \"q\" 'a' b"_s;
        QTest::newRow("numeric") << u"&#169; &#xE9;&#XE9; &#0; &#xD800; &#1114112; &#zz;"_s
                                 << u"© éé"_s;
        QTest::newRow("dashes") << u"a&ndash;b&mdash;c &copy;"_s << u"a–b—c ©"_s;
        QTest::newRow("unknown entity") << u"x &bogus; y"_s << u"x y"_s;
        QTest::newRow("bare ampersand") << u"Fish & Chips"_s << u"Fish & Chips"_s;
        QTest::newRow("long entity-like")
            << u"a &abcdefghijklmnop; b"_s << u"a &abcdefghijklmnop; b"_s;
        QTest::newRow("unterminated tag") << u"Before <span class="_s << u"Before"_s;
        QTest::newRow("control characters") << u"a\tb\x01"
                                               "c"_s
                                            << u"a b c"_s;
        QTest::newRow("whitespace") << u"  <b>a</b>\n\n<i>b</i> "_s << u"a b"_s;
    }

    void htmlBecomesPlainText()
    {
        QFETCH(QString, html);
        QFETCH(QString, text);
        QCOMPARE(htmlToText(html), text);
    }

    void htmlTextIsCut()
    {
        QCOMPARE(htmlToText(u"abcdefghij"_s, 5), u"abcd…"_s);
        QCOMPARE(htmlToText(u"abcdefghij"_s, 0), u"abcdefghij"_s);
        QCOMPARE(htmlToText(u"abc de"_s, 5), u"abc…"_s);
    }

    void attributionJoinsTheNonEmptyParts()
    {
        QCOMPARE(attributionText(u"Ann"_s, u"CC BY 4.0"_s, u"Wikimedia Commons"_s),
            u"Ann · CC BY 4.0 · Wikimedia Commons"_s);
        QCOMPARE(attributionText(u" "_s, u"CC0"_s, QString()), u"CC0"_s);
    }

    void captionsFromFileTitles()
    {
        QCOMPARE(captionFromFileTitle(u"File:01 Gorges du Tarn Roc des Hourtous.jpg"_s),
            u"Gorges du Tarn Roc des Hourtous"_s);
        QCOMPARE(captionFromFileTitle(u"File:Lake_Louise_2019.JPEG"_s), u"Lake Louise 2019"_s);
        QCOMPARE(captionFromFileTitle(u"Plain"_s), u"Plain"_s);
    }
};

QTEST_GUILESS_MAIN(TestLicence)
#include "test_licence.moc"
