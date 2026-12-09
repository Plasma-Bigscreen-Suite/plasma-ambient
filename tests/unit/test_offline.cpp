#include "offline.h"

#include <QJsonArray>
#include <QTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

OfflineEntry entry(const QString &scene, qint64 bytes)
{
    return { scene, offlineFileName(scene, 1080, u"vp9"_s),
        QUrl(u"https://upload.wikimedia.org/x/%1.webm"_s.arg(scene)), bytes, 1080, u"vp9"_s,
        1765000000 };
}

} // namespace

class TestOffline : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void theIndexKeepsItsOwnAccount()
    {
        OfflineIndex index;
        QCOMPARE(index.totalBytes(), 0);
        index.put(entry(u"sonoma-creek"_s, 1000));
        index.put(entry(u"fife-creek"_s, 500));
        QCOMPARE(index.scenes(), QStringList({ u"fife-creek"_s, u"sonoma-creek"_s }));
        QCOMPARE(index.totalBytes(), 1500);
        QVERIFY(index.contains(u"fife-creek"_s));
        QCOMPARE(index.entry(u"fife-creek"_s).bytes, 500);
        // A second copy of a scene replaces the first.
        index.put(entry(u"fife-creek"_s, 700));
        QCOMPARE(index.totalBytes(), 1700);
        index.remove(u"fife-creek"_s);
        QVERIFY(!index.contains(u"fife-creek"_s));
        QCOMPARE(index.totalBytes(), 1000);
    }

    void theIndexRoundTrips()
    {
        OfflineIndex index;
        index.put(entry(u"sonoma-creek"_s, 1000));
        index.put(entry(u"fife-creek"_s, 6000000000));
        const QJsonObject json = index.toJson();
        QCOMPARE(json.value("version"_L1).toInt(), 1);
        QCOMPARE(
            json.value("entries"_L1).toArray().first()["scene"_L1].toString(), u"fife-creek"_s);
        const OfflineIndex back = OfflineIndex::fromJson(json);
        QCOMPARE(back.scenes(), index.scenes());
        const OfflineEntry fife = back.entry(u"fife-creek"_s);
        QCOMPARE(fife.bytes, 6000000000);
        QCOMPARE(fife.file, u"fife-creek-1080p.vp9.webm"_s);
        QCOMPARE(fife.url, QUrl(u"https://upload.wikimedia.org/x/fife-creek.webm"_s));
        QCOMPARE(fife.height, 1080);
        QCOMPARE(fife.codec, u"vp9"_s);
        QCOMPARE(fife.savedAt, 1765000000);
    }

    void malformedEntriesAreSkipped()
    {
        QJsonArray entries;
        OfflineIndex one;
        one.put(entry(u"fife-creek"_s, 10));
        QJsonObject valid = one.toJson()["entries"_L1].toArray().first().toObject();
        entries.append(valid);
        QJsonObject empty = valid;
        empty["bytes"_L1] = 0;
        empty["scene"_L1] = u"empty"_s;
        empty["file"_L1] = u"empty-1080p.vp9.webm"_s;
        entries.append(empty);
        QJsonObject escape = valid;
        escape["scene"_L1] = u"other"_s;
        escape["file"_L1] = u"../../.bashrc"_s;
        entries.append(escape);
        entries.append(u"not an object"_s);
        const OfflineIndex index = OfflineIndex::fromJson({ { u"entries"_s, entries } });
        QCOMPARE(index.scenes(), QStringList { u"fife-creek"_s });
        QVERIFY(OfflineIndex::fromJson({ }).scenes().isEmpty());
    }

    void fileNamesFollowTheCatalogue()
    {
        QCOMPARE(offlineFileName(u"rialto-beach-waves"_s, 2160, u"vp9"_s),
            u"rialto-beach-waves-2160p.vp9.webm"_s);
        QCOMPARE(offlineFileName(u"../x"_s, 1080, u"vp9"_s), QString());
        QCOMPARE(offlineFileName(u"x"_s, 1080, u"../vp9"_s), QString());
        QCOMPARE(offlineFileName(u"x"_s, 0, u"vp9"_s), QString());
        QCOMPARE(offlineFileName(QString(), 1080, u"vp9"_s), QString());
    }

    void downloadsNeedRoom()
    {
        const qint64 gb = 1LL << 30;
        QCOMPARE(roomFor(gb, 0, 100 * gb), Room::Ok);
        QCOMPARE(roomFor(gb, 15 * gb, 100 * gb), Room::Ok);
        QCOMPARE(roomFor(gb + 1, 15 * gb, 100 * gb), Room::TooLarge);
        QCOMPARE(roomFor(gb, 0, 3 * gb), Room::Ok);
        QCOMPARE(roomFor(gb + 1, 0, 3 * gb), Room::DiskFull);
    }

    void sizesReadWell()
    {
        QCOMPARE(byteSize(0), u"1 MB"_s);
        QCOMPARE(byteSize(12345678), u"12 MB"_s);
        QCOMPARE(byteSize(162 * 1000 * 1000), u"154 MB"_s);
        QCOMPARE(byteSize(1023LL << 20), u"1023 MB"_s);
        QCOMPARE(byteSize(1536LL << 20), u"1.5 GB"_s);
    }
};

QTEST_GUILESS_MAIN(TestOffline)
#include "test_offline.moc"
