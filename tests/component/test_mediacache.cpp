#include "fakeclock.h"
#include "mediacache.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

void writeFile(const QString &path, qint64 bytes)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QByteArray(bytes, 'x'));
}

QJsonObject details(const QString &title)
{
    return { { u"title"_s, title } };
}

} // namespace

class TestMediaCache : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void defaultDirectoryIsUnderTheCacheHome()
    {
        QVERIFY(MediaCache::defaultDirectory().endsWith(u"/plasma-ambient"_s));
    }

    void storesWithModes()
    {
        QTemporaryDir temp;
        fake::FakeClock clock;
        MediaCache cache(temp.filePath(u"cache"_s), clock);
        QVERIFY(cache.prepare());
        const auto ownerOnly
            = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
        QCOMPARE(QFile::permissions(temp.filePath(u"cache"_s)) & 0x7077, ownerOnly);
        QCOMPARE(QFile::permissions(temp.filePath(u"cache/media"_s)) & 0x7077, ownerOnly);
        writeFile(cache.filePath(u"commons-1"_s), 100);
        cache.add(u"commons-1"_s, details(u"one"_s));
        QVERIFY(cache.contains(u"commons-1"_s));
        QCOMPARE(cache.totalBytes(), 100);
        QCOMPARE(cache.details(u"commons-1"_s).value(u"title"_s).toString(), u"one"_s);
        QVERIFY(cache.save());
    }

    void invalidKeysAreNotStored()
    {
        QTemporaryDir temp;
        fake::FakeClock clock;
        MediaCache cache(temp.path(), clock);
        cache.add(u"../escape"_s, { });
        QVERIFY(cache.keys().isEmpty());
    }

    void evictsLeastRecentlyUsedButNotKept()
    {
        QTemporaryDir temp;
        fake::FakeClock clock;
        MediaCache cache(temp.path(), clock);
        QVERIFY(cache.prepare());
        for (const QString &key : { u"commons-a"_s, u"commons-b"_s, u"commons-c"_s }) {
            writeFile(cache.filePath(key), 100);
            cache.add(key, { });
            clock.advance(1000);
        }
        cache.touch(u"commons-a"_s);
        // b is now the oldest, then c; a is on screen anyway.
        const QStringList removed = cache.evict(150, { u"commons-a"_s });
        QCOMPARE(removed, (QStringList { u"commons-b"_s, u"commons-c"_s }));
        QVERIFY(!QFile::exists(cache.filePath(u"commons-b"_s)));
        QVERIFY(QFile::exists(cache.filePath(u"commons-a"_s)));
        QCOMPARE(cache.keys(), QStringList { u"commons-a"_s });
    }

    void indexSurvivesRestart()
    {
        QTemporaryDir temp;
        fake::FakeClock clock;
        {
            MediaCache cache(temp.path(), clock);
            QVERIFY(cache.prepare());
            writeFile(cache.filePath(u"nasa-x"_s), 10);
            cache.add(u"nasa-x"_s, details(u"x"_s));
            QVERIFY(cache.save());
        }
        MediaCache again(temp.path(), clock);
        again.load();
        QCOMPARE(again.keys(), QStringList { u"nasa-x"_s });
        QCOMPARE(again.details(u"nasa-x"_s).value(u"title"_s).toString(), u"x"_s);
    }

    void orphanFilesAreRemovedOnLoad()
    {
        QTemporaryDir temp;
        fake::FakeClock clock;
        MediaCache cache(temp.path(), clock);
        QVERIFY(cache.prepare());
        writeFile(cache.filePath(u"commons-kept"_s), 10);
        writeFile(cache.filePath(u"commons-gone"_s), 10);
        cache.add(u"commons-kept"_s, { });
        cache.add(u"commons-gone"_s, { });
        QVERIFY(cache.save());
        QFile::remove(cache.filePath(u"commons-gone"_s));
        writeFile(cache.filePath(u"orphan"_s), 10);
        writeFile(cache.filePath(u".commons-x.part"_s), 10);

        MediaCache again(temp.path(), clock);
        again.load();
        QCOMPARE(again.keys(), QStringList { u"commons-kept"_s });
        QCOMPARE(QDir(temp.filePath(u"media"_s)).entryList(QDir::Files | QDir::Hidden),
            QStringList { u"commons-kept"_s });
    }

    void missingIndexIsEmpty()
    {
        QTemporaryDir temp;
        fake::FakeClock clock;
        MediaCache cache(temp.path(), clock);
        cache.load();
        QVERIFY(cache.keys().isEmpty());
        QCOMPARE(cache.totalBytes(), 0);
    }

    void purgePrefix()
    {
        QTemporaryDir temp;
        fake::FakeClock clock;
        MediaCache cache(temp.path(), clock);
        QVERIFY(cache.prepare());
        for (const QString &key : { u"immich-1"_s, u"immich-2"_s, u"commons-1"_s }) {
            writeFile(cache.filePath(key), 10);
            cache.add(key, { });
        }
        cache.purgePrefix(u"immich-"_s);
        QCOMPARE(cache.keys(), QStringList { u"commons-1"_s });
        QVERIFY(!QFile::exists(cache.filePath(u"immich-1"_s)));
        cache.remove(u"commons-1"_s);
        QVERIFY(!cache.contains(u"commons-1"_s));
    }

    void unwritableDirectoryFails()
    {
        QTemporaryDir temp;
        writeFile(temp.filePath(u"file"_s), 1);
        fake::FakeClock clock;
        MediaCache cache(temp.filePath(u"file/cache"_s), clock);
        QVERIFY(!cache.prepare());
        QTest::ignoreMessage(QtWarningMsg, "cannot write the cache index");
        QVERIFY(!cache.save());
    }
};

QTEST_GUILESS_MAIN(TestMediaCache)
#include "test_mediacache.moc"
