#include "playlist.h"
#include "testrandom.h"

#include <QSet>
#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {
QStringList names(int count)
{
    QStringList items;
    for (int i = 0; i < count; ++i)
        items.append(QString::number(i));
    return items;
}
} // namespace

class TestPlaylist : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void emptyPlaylistGivesNothing()
    {
        Playlist playlist(test::seeded(1));
        QVERIFY(playlist.isEmpty());
        QCOMPARE(playlist.next(), QString());
        QVERIFY(playlist.history().isEmpty());
    }

    void showsEveryItemOncePerRound()
    {
        Playlist playlist(test::seeded(7));
        playlist.setItems(names(20));
        QSet<QString> seen;
        for (int i = 0; i < 20; ++i)
            seen.insert(playlist.next());
        QCOMPARE(seen.size(), 20);
    }

    void neverRepeatsRecentItemsAcrossRounds()
    {
        for (quint32 seed = 0; seed < 50; ++seed) {
            Playlist playlist(test::seeded(seed), 5);
            playlist.setItems(names(8));
            QStringList shown;
            for (int i = 0; i < 80; ++i)
                shown.append(playlist.next());
            for (int i = 1; i < shown.size(); ++i) {
                // The window is min(history, items - 1) = 5: no item comes back within 5 draws.
                const QStringList before = shown.mid(qMax(0, i - 5), qMin(i, 5));
                QVERIFY2(
                    !before.contains(shown[i]), qPrintable(u"seed %1 at %2"_s.arg(seed).arg(i)));
            }
        }
    }

    void twoItemsAlternate()
    {
        Playlist playlist(test::seeded(3));
        playlist.setItems({ u"a"_s, u"b"_s });
        QString last = playlist.next();
        for (int i = 0; i < 10; ++i) {
            const QString item = playlist.next();
            QVERIFY(item != last);
            last = item;
        }
    }

    void oneItemRepeats()
    {
        Playlist playlist(test::seeded(3));
        playlist.setItems({ u"only"_s });
        QCOMPARE(playlist.next(), u"only"_s);
        QCOMPARE(playlist.next(), u"only"_s);
    }

    void duplicatesAndEmptyNamesAreDropped()
    {
        Playlist playlist(test::seeded(3));
        playlist.setItems({ u"a"_s, u""_s, u"a"_s, u"b"_s });
        QCOMPARE(playlist.items(), (QStringList { u"a"_s, u"b"_s }));
    }

    void changingItemsKeepsTheDeckAndHistory()
    {
        Playlist playlist(test::fixed(0), 3);
        playlist.setItems({ u"a"_s, u"b"_s, u"c"_s });
        const QString first = playlist.next();
        // "a" is removed, "d" joins at a random place of what is left (here: the front).
        playlist.setItems({ u"b"_s, u"c"_s, u"d"_s });
        QCOMPARE(playlist.history(), QStringList { first });
        QSet<QString> rest;
        for (int i = 0; i < 3; ++i)
            rest.insert(playlist.next());
        QVERIFY(!rest.contains(u"a"_s));
        QVERIFY(rest.contains(u"d"_s));
    }

    void historyIsBounded()
    {
        Playlist playlist(test::seeded(9), 4);
        playlist.setItems(names(10));
        for (int i = 0; i < 30; ++i)
            playlist.next();
        QCOMPARE(playlist.history().size(), 4);
    }

    void uniformCoversTheRange()
    {
        QCOMPARE(uniform(test::fixed(0), 2.0, 4.0), 2.0);
        QCOMPARE(uniform(test::fixed(1), 2.0, 4.0), 4.0);
        QCOMPARE(uniform(test::fixed(0.5), 0.0, 1.0), 0.5);
    }
};

QTEST_GUILESS_MAIN(TestPlaylist)
#include "test_playlist.moc"
