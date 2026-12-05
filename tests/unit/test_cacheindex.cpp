#include "cacheindex.h"

#include <QJsonArray>
#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

class TestCacheIndex : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void keysAreSafeFileNames()
    {
        QVERIFY(validCacheKey(u"commons-123"_s));
        QVERIFY(validCacheKey(u"immich-6f1c2a3b-1d2e-4f50-8a9b-0c1d2e3f4a5b"_s));
        QVERIFY(validCacheKey(u"a.b_c"_s));
        QVERIFY(!validCacheKey(u""_s));
        QVERIFY(!validCacheKey(u".hidden"_s));
        QVERIFY(!validCacheKey(u"../up"_s));
        QVERIFY(!validCacheKey(u"a/b"_s));
        QVERIFY(!validCacheKey(QString(129, u'a')));
        QVERIFY(validCacheKey(QString(128, u'a')));
    }

    void putTouchRemoveKeepTheTotal()
    {
        CacheIndex index;
        index.put(u"a"_s, 100, 1, { { u"title"_s, u"A"_s } });
        index.put(u"b"_s, 50, 2, { });
        QCOMPARE(index.totalBytes(), 150);
        QCOMPARE(index.count(), 2);
        index.put(u"a"_s, 10, 3, { });
        QCOMPARE(index.totalBytes(), 60);
        QVERIFY(index.touch(u"b"_s, 9));
        QCOMPARE(index.entry(u"b"_s).lastUsed, 9);
        QVERIFY(!index.touch(u"zz"_s, 9));
        index.remove(u"zz"_s);
        index.remove(u"a"_s);
        QCOMPARE(index.totalBytes(), 50);
        QVERIFY(!index.contains(u"a"_s));
        QVERIFY(index.contains(u"b"_s));
    }

    void evictsLeastRecentlyUsedFirstAndKeepsWhatIsShown()
    {
        CacheIndex index;
        index.put(u"old"_s, 40, 1, { });
        index.put(u"shown"_s, 40, 2, { });
        index.put(u"mid"_s, 40, 3, { });
        index.put(u"tie-b"_s, 40, 4, { });
        index.put(u"tie-a"_s, 40, 4, { });
        index.put(u"new"_s, 40, 5, { });
        QCOMPARE(index.evict(1000), QStringList());
        const QStringList evicted = index.evict(100, { u"shown"_s });
        QCOMPARE(evicted, (QStringList { u"old"_s, u"mid"_s, u"tie-a"_s, u"tie-b"_s }));
        QCOMPARE(index.totalBytes(), 80);
        QCOMPARE(index.keys(), (QStringList { u"new"_s, u"shown"_s }));
    }

    void evictionStopsWhenOnlyKeptEntriesAreLeft()
    {
        CacheIndex index;
        index.put(u"shown"_s, 500, 1, { });
        QVERIFY(index.evict(10, { u"shown"_s }).isEmpty());
        QCOMPARE(index.totalBytes(), 500);
    }

    void keysByPrefix()
    {
        CacheIndex index;
        index.put(u"nasa-2"_s, 1, 1, { });
        index.put(u"commons-1"_s, 1, 1, { });
        index.put(u"nasa-1"_s, 1, 1, { });
        QCOMPARE(index.keys(u"nasa-"_s), (QStringList { u"nasa-1"_s, u"nasa-2"_s }));
    }

    void roundTripsThroughJsonAndSkipsBadEntries()
    {
        CacheIndex index;
        index.put(u"a"_s, 10, 5, { { u"title"_s, u"T"_s } });
        QJsonObject json = index.toJson();
        QCOMPARE(json.value("version"_L1).toInt(), 1);
        QJsonArray entries = json.value("entries"_L1).toArray();
        entries.append(
            QJsonObject { { u"key"_s, u"../x"_s }, { u"bytes"_s, 1 }, { u"last_used"_s, 1 } });
        entries.append(
            QJsonObject { { u"key"_s, u"b"_s }, { u"bytes"_s, -1 }, { u"last_used"_s, 1 } });
        entries.append(QJsonObject { { u"key"_s, u"c"_s }, { u"bytes"_s, 1 } });
        entries.append(u"junk"_s);
        json.insert(u"entries"_s, entries);
        const CacheIndex back = CacheIndex::fromJson(json);
        QCOMPARE(back.count(), 1);
        QCOMPARE(back.entry(u"a"_s).details.value("title"_L1).toString(), u"T"_s);
        QCOMPARE(back.entry(u"a"_s).lastUsed, 5);
        QCOMPARE(back.totalBytes(), 10);
    }
};

QTEST_GUILESS_MAIN(TestCacheIndex)
#include "test_cacheindex.moc"
