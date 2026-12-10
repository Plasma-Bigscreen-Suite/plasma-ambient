#include "fakeclock.h"
#include "fakehttp.h"
#include "offlinestore.h"
#include "rangedfile.h"
#include "scenic.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

#include <csignal>
#include <sys/resource.h>
#include <unistd.h>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

constexpr double kFast = 4e9;
constexpr qint64 kPlenty = 100LL << 30;

Rendition copyOf(const QUrl &url, qint64 bytes)
{
    return { url, u"vp9"_s, { 1920, 1080 }, bytes, 8 };
}

QStringList filesIn(const QString &directory)
{
    QStringList names = QDir(directory).entryList(QDir::Files | QDir::Hidden);
    names.sort();
    return names;
}

void writeFile(const QString &path, qint64 bytes)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QByteArray(bytes, 'x'));
}

struct Setup {
    QTemporaryDir temp;
    fake::FakeClock clock;
    fake::FakeHttp host;
    QString folder = temp.filePath(u"offline-scenery"_s);
    OfflineStore store { folder, clock, { host.origin() }, kFast };
    Setup()
    {
        store.setAvailableBytes([] { return kPlenty; });
    }
};

} // namespace

class TestOfflineStore : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // "Download for offline use": exactly one file, of exactly the announced size, in the
    // offline folder, listed in its own index; removing it leaves nothing.
    void aDownloadWritesOneFileOfTheAnnouncedSize()
    {
        Setup s;
        const QByteArray data(300000, 'v');
        s.host.route(u"/scene.webm"_s, { 200, data });
        QSignalSpy finished(&s.store, &OfflineStore::finished);
        QSignalSpy changed(&s.store, &OfflineStore::changed);
        QSignalSpy progress(&s.store, &OfflineStore::progressChanged);
        QString problem;
        QVERIFY(s.store.download(
            u"sonoma-creek"_s, copyOf(s.host.url(u"/scene.webm"_s), data.size()), &problem));
        QCOMPARE(s.store.downloading(), u"sonoma-creek"_s);
        QCOMPARE(s.store.expected(), data.size());
        QVERIFY(finished.wait(10000));
        QCOMPARE(finished.first(), (QVariantList { u"sonoma-creek"_s, true, QString() }));
        QCOMPARE(changed.size(), 1);
        QVERIFY(progress.size() >= 3);
        QCOMPARE(s.store.received(), data.size());
        QVERIFY(s.store.downloading().isEmpty());
        QCOMPARE(s.host.requests.first().headers.value("user-agent"), userAgent());

        QCOMPARE(
            filesIn(s.folder), (QStringList { u"index.json"_s, u"sonoma-creek-1080p.vp9.webm"_s }));
        const QString path = s.store.filePath(u"sonoma-creek"_s);
        QCOMPARE(QFileInfo(path).size(), data.size());
        QCOMPARE(
            QFile::permissions(path) & 0x7077, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        QCOMPARE(QFile::permissions(s.folder) & 0x7077,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        QCOMPARE(s.store.scenes(), QStringList { u"sonoma-creek"_s });
        QVERIFY(s.store.contains(u"sonoma-creek"_s));
        QCOMPARE(s.store.totalBytes(), data.size());
        QCOMPARE(s.store.entry(u"sonoma-creek"_s).savedAt, s.clock.wall.toSecsSinceEpoch());
        QCOMPARE(s.store.directory(), s.folder);

        // A second store reads the index.
        OfflineStore again(s.folder, s.clock, { s.host.origin() });
        again.load();
        QCOMPARE(again.scenes(), QStringList { u"sonoma-creek"_s });

        QVERIFY(s.store.remove(u"sonoma-creek"_s));
        QVERIFY(!s.store.remove(u"sonoma-creek"_s));
        QCOMPARE(filesIn(s.folder), QStringList { u"index.json"_s });
        QCOMPARE(changed.size(), 2);
        QCOMPARE(s.store.totalBytes(), 0);
    }

    void cancellingRemovesThePartialFile()
    {
        Setup s;
        OfflineStore slow(s.folder, s.clock, { s.host.origin() }, 800000);
        slow.setAvailableBytes([] { return kPlenty; });
        const QByteArray data(400000, 'v');
        s.host.route(u"/scene.webm"_s, { 200, data });
        QString problem;
        QVERIFY(slow.download(
            u"fife-creek"_s, copyOf(s.host.url(u"/scene.webm"_s), data.size()), &problem));
        QTRY_VERIFY(slow.received() > 0);
        QVERIFY(slow.received() < data.size());
        QSignalSpy finished(&slow, &OfflineStore::finished);
        slow.cancel();
        QCOMPARE(finished.first(), (QVariantList { u"fife-creek"_s, false, u"Cancelled"_s }));
        QCOMPARE(filesIn(s.folder), QStringList());
        QVERIFY(slow.scenes().isEmpty());
        slow.cancel(); // nothing to cancel
        QCOMPARE(finished.size(), 1);
    }

    void aFailedDownloadLeavesNothing_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<qint64>("announced");
        QTest::addColumn<bool>("drop");
        QTest::addColumn<QString>("problem");
        QTest::newRow("not found") << 404 << qint64(1000) << false << u"The host answered 404"_s;
        QTest::newRow("longer") << 200 << qint64(999) << false
                                << u"The host sent more than announced"_s;
        QTest::newRow("shorter") << 200 << qint64(1001) << false
                                 << u"The download is shorter than announced"_s;
        QTest::newRow("network") << 200 << qint64(1000) << true
                                 << u"The download failed: the network or the host"_s;
    }

    void aFailedDownloadLeavesNothing()
    {
        QFETCH(int, status);
        QFETCH(qint64, announced);
        QFETCH(bool, drop);
        QFETCH(QString, problem);
        Setup s;
        s.host.route(u"/scene.webm"_s, { status, QByteArray(1000, 'v'), { }, 0, drop });
        QSignalSpy finished(&s.store, &OfflineStore::finished);
        QString why;
        QVERIFY(s.store.download(
            u"fife-creek"_s, copyOf(s.host.url(u"/scene.webm"_s), announced), &why));
        QVERIFY(finished.wait(10000));
        QCOMPARE(finished.first(), (QVariantList { u"fife-creek"_s, false, problem }));
        QCOMPARE(filesIn(s.folder), QStringList());
        QVERIFY(s.store.scenes().isEmpty());
    }

    void aStalledDownloadFails()
    {
        Setup s;
        s.host.route(u"/scene.webm"_s, { 200, QByteArray(1000, 'v'), { }, 3000 });
        QSignalSpy finished(&s.store, &OfflineStore::finished);
        QString why;
        QVERIFY(
            s.store.download(u"fife-creek"_s, copyOf(s.host.url(u"/scene.webm"_s), 1000), &why));
        QTest::qWait(200);
        QVERIFY(finished.isEmpty());
        s.clock.advance(60001);
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(finished.first().last().toString(), u"The download stalled"_s);
        QCOMPARE(filesIn(s.folder), QStringList());
    }

    void redirectsStayWithinTheOrigins()
    {
        Setup s;
        s.host.route(u"/moved.webm"_s, { 200, QByteArray(1000, 'v'), { }, 300 });
        s.host.route(u"/scene.webm"_s, { 302, { }, { { "Location", "/moved.webm" } } });
        s.host.route(
            u"/away.webm"_s, { 302, { }, { { "Location", "http://127.0.0.1:9/x.webm" } } });
        QSignalSpy finished(&s.store, &OfflineStore::finished);
        QString why;
        QVERIFY(
            s.store.download(u"fife-creek"_s, copyOf(s.host.url(u"/scene.webm"_s), 1000), &why));
        QVERIFY(finished.wait(10000));
        QVERIFY(finished.first().at(1).toBool());
        QVERIFY(
            s.store.download(u"sonoma-creek"_s, copyOf(s.host.url(u"/away.webm"_s), 1000), &why));
        QVERIFY(finished.wait(10000));
        QVERIFY(!finished.last().at(1).toBool());
        QCOMPARE(s.store.scenes(), QStringList { u"fife-creek"_s });
    }

    void downloadsAreRefusedWithAReason()
    {
        Setup s;
        s.host.route(u"/scene.webm"_s, { 200, QByteArray(1000, 'v'), { }, 1000 });
        const Rendition copy = copyOf(s.host.url(u"/scene.webm"_s), 1000);
        QString why;
        QVERIFY(!s.store.download(u"../x"_s, copy, &why));
        QCOMPARE(why, u"This copy cannot be downloaded"_s);
        QVERIFY(
            !s.store.download(u"x"_s, copyOf(QUrl(u"http://127.0.0.1:9/x.webm"_s), 1000), &why));
        QCOMPARE(why, u"This copy cannot be downloaded"_s);
        QVERIFY(!s.store.download(u"x"_s, copyOf(copy.url, 0), &why));
        QCOMPARE(why, u"This copy cannot be downloaded"_s);

        // The offline total has its own limit, and the disk keeps room to spare.
        QVERIFY(!s.store.download(u"x"_s, copyOf(copy.url, kMaxOfflineBytes + 1), &why));
        QCOMPARE(why, u"Downloads may take at most 16.0 GB in all"_s);
        s.store.setAvailableBytes([] { return kKeepFreeBytes + 999; });
        QVERIFY(!s.store.download(u"x"_s, copy, &why));
        QCOMPARE(why, u"Not enough free disk space"_s);
        s.store.setAvailableBytes([] { return kPlenty; });

        QVERIFY(s.store.download(u"x"_s, copy, &why));
        QVERIFY(!s.store.download(u"y"_s, copy, &why));
        QCOMPARE(why, u"Another download is running"_s);
        QSignalSpy finished(&s.store, &OfflineStore::finished);
        QVERIFY(finished.wait(10000));
        QVERIFY(!s.store.download(u"x"_s, copy, &why));
        QCOMPARE(why, u"This scene is downloaded already"_s);
    }

    void theRealDiskIsAsked()
    {
        QTemporaryDir temp;
        fake::FakeClock clock;
        fake::FakeHttp host;
        OfflineStore store(temp.path(), clock, { host.origin() });
        QString why;
        // Every test machine has a few bytes and 2 GB to spare.
        QVERIFY(store.download(u"x"_s, copyOf(host.url(u"/x.webm"_s), 10), &why));
        store.cancel();
    }

    void aFolderThatCannotBeMadeIsReported()
    {
        QTemporaryDir temp;
        writeFile(temp.filePath(u"file"_s), 1);
        fake::FakeClock clock;
        fake::FakeHttp host;
        OfflineStore store(temp.filePath(u"file/offline"_s), clock, { host.origin() });
        QString why;
        QVERIFY(!store.download(u"x"_s, copyOf(host.url(u"/x.webm"_s), 10), &why));
        QCOMPARE(why, u"The folder for downloads cannot be made"_s);
    }

    void noFileHandlesLeftIsReported()
    {
        Setup s;
        QVERIFY(QDir().mkpath(s.folder));
        rlimit saved { };
        QCOMPARE(getrlimit(RLIMIT_NOFILE, &saved), 0);
        rlimit tight = saved;
        tight.rlim_cur = std::min<rlim_t>(saved.rlim_cur, 512);
        QCOMPARE(setrlimit(RLIMIT_NOFILE, &tight), 0);
        QList<int> extra;
        for (int fd; (fd = dup(0)) >= 0;)
            extra.append(fd);
        QString why;
        const bool started = s.store.download(u"x"_s, copyOf(s.host.url(u"/x.webm"_s), 10), &why);
        for (const int fd : std::as_const(extra))
            close(fd);
        setrlimit(RLIMIT_NOFILE, &saved);
        QVERIFY(!started);
        QCOMPARE(why, u"The download cannot be written"_s);
    }

    void aFullDiskFailsTheDownload()
    {
        Setup s;
        s.host.route(u"/scene.webm"_s, { 200, QByteArray(300000, 'v') });
        QSignalSpy finished(&s.store, &OfflineStore::finished);
        QString why;
        // Files may grow to 1000 bytes only (the signal the kernel sends then is ignored).
        const auto previous = std::signal(SIGXFSZ, SIG_IGN);
        rlimit saved { };
        QCOMPARE(getrlimit(RLIMIT_FSIZE, &saved), 0);
        rlimit tight = saved;
        tight.rlim_cur = 1000;
        QCOMPARE(setrlimit(RLIMIT_FSIZE, &tight), 0);
        const bool started
            = s.store.download(u"x"_s, copyOf(s.host.url(u"/scene.webm"_s), 300000), &why);
        const bool ended = started && finished.wait(10000);
        setrlimit(RLIMIT_FSIZE, &saved);
        std::signal(SIGXFSZ, previous);
        QVERIFY(ended);
        QCOMPARE(finished.first().last().toString(), u"The download cannot be written"_s);
        QCOMPARE(filesIn(s.folder), QStringList());
    }

    void aCopyThatCannotBeKeptIsRemoved()
    {
        // The folder vanishes while downloading: the copy cannot be put in place.
        Setup s;
        OfflineStore slow(s.folder, s.clock, { s.host.origin() }, 800000);
        slow.setAvailableBytes([] { return kPlenty; });
        s.host.route(u"/scene.webm"_s, { 200, QByteArray(20000, 'v') });
        QSignalSpy finished(&slow, &OfflineStore::finished);
        QString why;
        QVERIFY(slow.download(u"x"_s, copyOf(s.host.url(u"/scene.webm"_s), 20000), &why));
        QVERIFY(QDir(s.folder).removeRecursively());
        QVERIFY(finished.wait(10000));
        QCOMPARE(finished.first(),
            (QVariantList { u"x"_s, false, u"The download cannot be written"_s }));
        QVERIFY(slow.scenes().isEmpty());

        // The index cannot be written: the copy is not kept either.
        Setup t;
        t.host.route(u"/scene.webm"_s, { 200, QByteArray(1000, 'v') });
        QSignalSpy ended(&t.store, &OfflineStore::finished);
        QVERIFY(QDir().mkpath(t.folder + u"/index.json"_s));
        QVERIFY(t.store.download(u"x"_s, copyOf(t.host.url(u"/scene.webm"_s), 1000), &why));
        QVERIFY(ended.wait(10000));
        QCOMPARE(
            ended.first(), (QVariantList { u"x"_s, false, u"The download cannot be written"_s }));
        QVERIFY(t.store.scenes().isEmpty());
        QVERIFY(!QFile::exists(t.folder + u"/x-1080p.vp9.webm"_s));
    }

    void aCopyThatCannotBeDeletedStays()
    {
        Setup s;
        s.host.route(u"/scene.webm"_s, { 200, QByteArray(1000, 'v') });
        QSignalSpy finished(&s.store, &OfflineStore::finished);
        QString why;
        QVERIFY(s.store.download(u"x"_s, copyOf(s.host.url(u"/scene.webm"_s), 1000), &why));
        QVERIFY(finished.wait(10000));
        // Something that is not a file stands in its place (permissions do not stop root).
        const QString path = s.store.filePath(u"x"_s);
        QVERIFY(QFile::remove(path));
        QVERIFY(QDir().mkpath(path));
        writeFile(path + u"/inside"_s, 1);
        const bool removed = s.store.remove(u"x"_s);
        QVERIFY(QDir(path).removeRecursively());
        QVERIFY(!removed);
        QVERIFY(s.store.contains(u"x"_s));
        // A copy whose file is gone already is removed from the index.
        QVERIFY(!QFile::exists(path));
        QVERIFY(s.store.remove(u"x"_s));
    }

    void loadingCleansUp()
    {
        QTemporaryDir temp;
        fake::FakeClock clock;
        const QString folder = temp.filePath(u"offline"_s);
        QVERIFY(QDir().mkpath(folder));
        OfflineIndex index;
        for (const auto &[scene, bytes] : QList<QPair<QString, qint64>> {
                 { u"kept"_s, 10 }, { u"short"_s, 10 }, { u"gone"_s, 10 } })
            index.put({ scene, offlineFileName(scene, 1080, u"vp9"_s), QUrl(), bytes, 1080,
                u"vp9"_s, 0 });
        QFile file(folder + u"/index.json"_s);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(index.toJson()).toJson());
        file.close();
        writeFile(folder + u"/kept-1080p.vp9.webm"_s, 10);
        writeFile(folder + u"/short-1080p.vp9.webm"_s, 5);
        writeFile(folder + u"/.kept-1080p.vp9.webm.XYZ123"_s, 5); // a crash's partial file
        writeFile(folder + u"/stray.webm"_s, 5);
        OfflineStore store(folder, clock, { });
        store.load();
        QCOMPARE(store.scenes(), QStringList { u"kept"_s });
        QCOMPARE(filesIn(folder), (QStringList { u"index.json"_s, u"kept-1080p.vp9.webm"_s }));
        OfflineStore again(folder, clock, { });
        again.load();
        QCOMPARE(again.scenes(), QStringList { u"kept"_s });
        // No folder yet: nothing.
        OfflineStore none(temp.filePath(u"none"_s), clock, { });
        none.load();
        QVERIFY(none.scenes().isEmpty());
        QVERIFY(!QFile::exists(temp.filePath(u"none"_s)));
    }

    void destroyingTheStoreCancels()
    {
        QTemporaryDir temp;
        fake::FakeClock clock;
        fake::FakeHttp host;
        host.route(u"/scene.webm"_s, { 200, QByteArray(1000, 'v'), { }, 2000 });
        const QString folder = temp.filePath(u"offline"_s);
        {
            OfflineStore store(folder, clock, { host.origin() });
            store.setAvailableBytes([] { return kPlenty; });
            QString why;
            QVERIFY(store.download(u"x"_s, copyOf(host.url(u"/scene.webm"_s), 1000), &why));
        }
        QCOMPARE(filesIn(folder), QStringList());
    }
};

QTEST_GUILESS_MAIN(TestOfflineStore)
#include "test_offlinestore.moc"
