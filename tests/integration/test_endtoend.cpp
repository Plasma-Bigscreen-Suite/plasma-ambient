// The real service and the real command line as child processes on the test's private bus, with
// a private home and XDG directories, offscreen. Fake web servers and fake peers (players,
// Glance, Assist, the screen saver) live in this process; idleness comes through the test hook
// PLASMA_AMBIENT_IDLE_FIFO.
#include "fakebridge.h"
#include "fakecomponent.h"
#include "fakeimmich.h"
#include "fakemprisplayer.h"
#include "fakescenic.h"
#include "fakescreensaver.h"
#include "rangedfile.h"
#include "updaterecord.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include <csignal>
#include <sys/stat.h>
#include <utility>

using namespace fake;
using namespace Qt::StringLiterals;

namespace {

const QString kServiceBinary
    = QStringLiteral(AMBIENT_BINARY_DIR "/src/service/plasma-ambient-service");
const QString kCliBinary = QStringLiteral(AMBIENT_BINARY_DIR "/src/cli/plasma-ambient");
const QString kName = u"org.bigscreen.Ambient"_s;

bool registered()
{
    return QDBusConnection::sessionBus().interface()->isServiceRegistered(kName);
}

struct CliResult {
    int code = -1;
    QJsonObject reply;
    QString err;
    QJsonObject result() const { return reply[u"result"_s].toObject(); }
    QString error() const { return reply[u"error"_s][u"code"_s].toString(); }
};

} // namespace

class TestEndToEnd : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<QTemporaryDir> m_home;
    std::unique_ptr<QProcess> m_service;
    QFile m_idle;
    QHash<QString, QString> m_env; // more for the service, set by a test

    QString path(const QString &relative) const { return m_home->filePath(relative); }
    QString cacheDir() const { return path(u"cache/plasma-ambient"_s); }
    QString configDir() const { return path(u"config/plasma-ambient"_s); }

    QProcessEnvironment environment() const
    {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(u"HOME"_s, m_home->path());
        env.insert(u"XDG_CONFIG_HOME"_s, path(u"config"_s));
        env.insert(u"XDG_DATA_HOME"_s, path(u"data"_s));
        env.insert(u"XDG_CACHE_HOME"_s, path(u"cache"_s));
        env.insert(u"XDG_STATE_HOME"_s, path(u"state"_s));
        env.insert(u"XDG_RUNTIME_DIR"_s, path(u"run"_s));
        env.insert(u"PLASMA_AMBIENT_ENDPOINTS"_s, path(u"endpoints.json"_s));
        env.insert(u"PLASMA_AMBIENT_IDLE_FIFO"_s, path(u"idle"_s));
        for (auto it = m_env.cbegin(); it != m_env.cend(); ++it)
            env.insert(it.key(), it.value());
        return env;
    }

    void writeEndpoints(const ambient::Endpoints &endpoints)
    {
        QJsonArray origins;
        for (const QString &origin : endpoints.downloadOrigins)
            origins.append(origin);
        const QJsonObject json { { u"commons"_s, endpoints.commons.toString() },
            { u"nasa"_s, endpoints.nasa.toString() },
            { u"releases"_s, u"http://127.0.0.1:9/releases"_s },
            { u"download_origins"_s, origins } };
        writeFile(path(u"endpoints.json"_s), QJsonDocument(json).toJson());
    }

    void writeOfflineEndpoints()
    {
        QFile::remove(path(u"endpoints.json"_s));
        QVERIFY(QFile::copy(
            QStringLiteral(AMBIENT_FIXTURES "/endpoints-offline.json"), path(u"endpoints.json"_s)));
    }

    static bool writeFile(const QString &file, const QByteArray &content)
    {
        QDir().mkpath(QFileInfo(file).path());
        QFile out(file);
        return out.open(QIODevice::WriteOnly | QIODevice::Truncate) && out.write(content) >= 0;
    }

    bool startService()
    {
        m_service = std::make_unique<QProcess>();
        m_service->setProcessEnvironment(environment());
        m_service->setProcessChannelMode(QProcess::ForwardedChannels);
        m_service->start(kServiceBinary, { });
        if (!QTest::qWaitFor(registered, 15000))
            return false;
        m_idle.close();
        m_idle.setFileName(path(u"idle"_s));
        return m_idle.open(QIODevice::WriteOnly | QIODevice::Unbuffered);
    }

    // SIGTERM; true when the service exited cleanly and gave up its name.
    bool stopService()
    {
        m_idle.close();
        if (!m_service)
            return true;
        ::kill(static_cast<pid_t>(m_service->processId()), SIGTERM);
        // The fakes of this process go on answering meanwhile.
        const bool exited
            = QTest::qWaitFor([this] { return m_service->state() == QProcess::NotRunning; }, 15000);
        const bool clean = exited && m_service->exitStatus() == QProcess::NormalExit
            && m_service->exitCode() == 0;
        m_service.reset();
        return clean && QTest::qWaitFor([] { return !registered(); }, 5000);
    }

    void idle(bool value)
    {
        const QByteArray line = value ? "idle\n" : "active\n";
        QCOMPARE(m_idle.write(line), line.size());
    }

    // Runs the command line while this process keeps serving its fakes.
    CliResult cli(const QStringList &arguments)
    {
        QProcess process;
        process.setProcessEnvironment(environment());
        process.start(kCliBinary, arguments);
        CliResult result;
        if (!QTest::qWaitFor([&process] { return process.state() == QProcess::NotRunning; }, 20000))
            return result;
        result.code = process.exitCode();
        result.reply = QJsonDocument::fromJson(process.readAllStandardOutput()).object();
        result.err = QString::fromUtf8(process.readAllStandardError());
        return result;
    }

    // What the service's settings window shows, after these keys (windowprobe.cpp); empty without
    // it.
    QJsonObject look(const QList<Qt::Key> &keys = { }, const QString &grab = { }) const
    {
        QJsonArray pressed;
        for (const Qt::Key key : keys)
            pressed.append(key);
        QLocalSocket probe;
        probe.connectToServer(path(u"probe"_s));
        if (!probe.waitForConnected(5000))
            return { };
        const QJsonObject request { { u"keys"_s, pressed }, { u"grab"_s, grab } };
        probe.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
        while (!probe.canReadLine()) {
            if (!probe.waitForReadyRead(10000))
                return { };
        }
        return QJsonDocument::fromJson(probe.readLine()).object();
    }

    // The same, once it has stopped moving.
    QJsonObject settledLook() const
    {
        QJsonObject before;
        QJsonObject now = look();
        for (int i = 0; i < 50 && now != before; ++i) {
            QTest::qWait(200);
            before = std::exchange(now, look());
        }
        return now;
    }

    static QJsonObject named(const QJsonObject &window, const QString &name)
    {
        for (const QJsonValue &item : window[u"items"_s].toArray()) {
            if (item[u"name"_s].toString() == name)
                return item.toObject();
        }
        return { };
    }

    QJsonObject state() { return cli({ u"state"_s }).result(); }
    QString session() { return state()[u"state"_s].toString(); }

    // Waits `ms` and returns the session then: for "does not start" checks, which have to wait.
    QString sessionAfter(int ms)
    {
        QTest::qWait(ms);
        return session();
    }

    static QSet<QString> downloaded(const FakeImmich &immich)
    {
        static const QRegularExpression media(u"^/api/assets/([^/]+)/thumbnail$"_s);
        QSet<QString> ids;
        for (const SeenRequest &request : immich.server.requests) {
            const QRegularExpressionMatch match = media.match(QString::fromUtf8(request.path()));
            if (match.hasMatch())
                ids.insert(match.captured(1));
        }
        return ids;
    }

    // People 1 and 2; assets 1 (person 1), 2 (person 2), 3 (both), 4 (nobody), 5 (person 1,
    // archived) and 6 (both, in the trash).
    static void fillPeople(FakeImmich &immich)
    {
        const QString p1 = FakeImmich::uuid(101);
        const QString p2 = FakeImmich::uuid(102);
        immich.people = { { p1, u"Ada"_s }, { p2, u"Ben"_s } };
        const auto asset = [](int n, const QStringList &people) {
            FakeAsset a;
            a.id = FakeImmich::uuid(n);
            a.people = people;
            return a;
        };
        immich.assets = { asset(1, { p1 }), asset(2, { p2 }), asset(3, { p1, p2 }), asset(4, { }) };
        FakeAsset archived = asset(5, { p1 });
        archived.visibility = u"archive"_s;
        FakeAsset trashed = asset(6, { p1, p2 });
        trashed.trashed = true;
        immich.assets << archived << trashed;
    }

    void anyVersusAll(FakeImmich::Shape shape)
    {
        FakeImmich immich(shape);
        fillPeople(immich);
        const QJsonObject secrets { { u"immich_url"_s, immich.base().toString() },
            { u"immich_api_key"_s, immich.key } };
        QVERIFY(writeFile(configDir() + u"/secrets.json"_s, QJsonDocument(secrets).toJson()));
        QFile::setPermissions(
            configDir() + u"/secrets.json"_s, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        const QString people = FakeImmich::uuid(101) + u',' + FakeImmich::uuid(102);
        const QSet<QString> any { FakeImmich::uuid(1), FakeImmich::uuid(2), FakeImmich::uuid(3) };
        const QSet<QString> all { FakeImmich::uuid(3) };

        for (const auto &[match, expected] :
            { std::pair { u"any"_s, any }, std::pair { u"all"_s, all } }) {
            QDir(cacheDir()).removeRecursively();
            immich.server.requests.clear();
            QVERIFY(startService());
            QTRY_VERIFY_WITH_TIMEOUT(state()[u"immich"_s][u"configured"_s].toBool(), 10000);
            QCOMPARE(cli({ u"configure"_s, u"source=immich"_s, u"people="_s + people,
                             u"people_match="_s + match, u"interval=5"_s })
                         .code,
                0);
            QCOMPARE(cli({ u"start"_s }).code, 0);
            // One new picture is fetched each time one is shown.
            QTRY_COMPARE_WITH_TIMEOUT(downloaded(immich), expected, 30000);
            QTest::qWait(1000);
            QCOMPARE(downloaded(immich), expected); // and nothing else
            QVERIFY(state()[u"immich"_s][u"connected"_s].toBool());
            QVERIFY(stopService());
        }
    }

    // Every file under the private home (its XDG folders and TMPDIR are in it), with its size.
    QHash<QString, qint64> filesInHome() const
    {
        QHash<QString, qint64> files;
        QDirIterator it(m_home->path(), QDir::Files | QDir::Hidden | QDir::System,
            QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            files.insert(it.filePath(), it.fileInfo().size());
        }
        return files;
    }

    static bool isVideo(const QString &file)
    {
        QFile in(file);
        // WebM and Matroska start with the EBML magic; MP4 has "ftyp" at 4.
        const QByteArray head = in.open(QIODevice::ReadOnly) ? in.read(12) : QByteArray();
        return head.startsWith("\x1a\x45\xdf\xa3") || head.mid(4, 4) == "ftyp";
    }

private Q_SLOTS:
    void init()
    {
        m_home = std::make_unique<QTemporaryDir>();
        QVERIFY(QDir().mkpath(path(u"run"_s)));
        QFile::setPermissions(path(u"run"_s),
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        QCOMPARE(::mkfifo(QFile::encodeName(path(u"idle"_s)).constData(), 0600), 0);
        writeOfflineEndpoints();
    }

    void cleanup()
    {
        QVERIFY(stopService());
        m_home.reset();
        m_env.clear();
    }

    void startStopNextThroughTheCli()
    {
        QVERIFY(startService());
        QCOMPARE(session(), u"idle"_s);
        CliResult result = cli({ u"next"_s });
        QCOMPARE(result.code, 1);
        QCOMPARE(result.error(), u"not_ready"_s);
        QCOMPARE(cli({ u"start"_s, u"--reason"_s, u"remote"_s }).code, 0);
        QCOMPARE(session(), u"active"_s);
        QCOMPARE(cli({ u"next"_s }).code, 0);
        QCOMPARE(cli({ u"plasma-ambient://stop"_s }).code, 0);
        QCOMPARE(session(), u"idle"_s);
        // Without the service the command line says so.
        QVERIFY(stopService());
        result = cli({ u"state"_s });
        QCOMPARE(result.code, 3);
        QVERIFY(result.err.contains(u"is plasma-ambient-service running?"_s));
    }

    void configureRoundTripAndPersistence()
    {
        QVERIFY(startService());
        CliResult result
            = cli({ u"configure"_s, u"interval=60"_s, u"show_clock=false"_s, u"style=pan"_s });
        QCOMPARE(result.code, 0);
        QCOMPARE(result.result()[u"interval"_s].toInt(), 60);
        result = cli({ u"configure"_s, u"interval=1"_s });
        QCOMPARE(result.code, 1);
        QCOMPARE(result.error(), u"invalid_request"_s);
        QVERIFY(stopService());
        QVERIFY(QFile::exists(configDir() + u"/settings.json"_s));
        QVERIFY(startService());
        const QJsonObject after = state();
        QCOMPARE(after[u"interval"_s].toInt(), 60);
        QCOMPARE(after[u"show_clock"_s].toBool(), false);
        QCOMPARE(after[u"style"_s].toString(), u"pan"_s);
    }

    void burnInProtectionThroughTheCliAndLinks()
    {
        QVERIFY(startService());
        QJsonObject before = state();
        QCOMPARE(before[u"burn_in_protection"_s].toString(), u"standard"_s);
        QCOMPARE(before[u"clock_position"_s].toString(), u"moving"_s);
        QCOMPARE(before[u"text_color"_s].toString(), u"shifting"_s);
        QCOMPARE(before[u"relocate_minutes"_s].toInt(), 5);
        // The level sets its keys; a key given with it wins.
        CliResult result
            = cli({ u"configure"_s, u"burn_in_protection=strong"_s, u"relocate_minutes=3"_s });
        QCOMPARE(result.code, 0);
        QCOMPARE(result.result()[u"text_color"_s].toString(), u"dim"_s);
        QCOMPARE(result.result()[u"relocate_minutes"_s].toInt(), 3);
        // Out of range or unknown: refused, nothing changes.
        for (const QString &bad : { u"relocate_minutes=0"_s, u"relocate_minutes=61"_s,
                 u"clock_position=middle"_s, u"text_color=red"_s, u"burn_in_protection=max"_s }) {
            result = cli({ u"configure"_s, bad });
            QCOMPARE(result.code, 1);
            QCOMPARE(result.error(), u"invalid_request"_s);
        }
        QCOMPARE(
            cli({ u"plasma-ambient://configure?clock_position=top_left&text_color=white"_s }).code,
            0);
        QVERIFY(stopService());
        QVERIFY(startService());
        const QJsonObject after = state();
        QCOMPARE(after[u"burn_in_protection"_s].toString(), u"strong"_s);
        QCOMPARE(after[u"clock_position"_s].toString(), u"top_left"_s);
        QCOMPARE(after[u"text_color"_s].toString(), u"white"_s);
        QCOMPARE(after[u"relocate_minutes"_s].toInt(), 3);
        // A session with them runs.
        QCOMPARE(cli({ u"start"_s }).code, 0);
        QCOMPARE(session(), u"active"_s);
    }

    // Picture quality: set from the command line and a link, refused when unknown, kept over a
    // restart; with 4K only the large photos are fetched, at full size, and get_state counts them.
    void minResolutionThroughTheCliLinksAndState()
    {
        FakeImmich immich;
        const auto asset = [](int n, QSize size) {
            FakeAsset a;
            a.id = FakeImmich::uuid(n);
            a.size = size;
            return a;
        };
        immich.assets = { asset(1, { 6000, 4000 }), asset(2, { 3024, 4032 }),
            asset(3, { 1920, 1080 }), asset(4, { 1280, 720 }) };
        const QJsonObject secrets { { u"immich_url"_s, immich.base().toString() },
            { u"immich_api_key"_s, immich.key } };
        QVERIFY(writeFile(configDir() + u"/secrets.json"_s, QJsonDocument(secrets).toJson()));
        QFile::setPermissions(
            configDir() + u"/secrets.json"_s, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        QVERIFY(startService());
        QCOMPARE(state()[u"min_resolution"_s].toString(), u"any"_s);
        for (const QString &bad : { u"min_resolution=8k"_s, u"min_resolution="_s,
                 u"min_resolution=4K"_s, u"min_resolution=1"_s }) {
            const CliResult result = cli({ u"configure"_s, bad });
            QCOMPARE(result.code, 1);
            QCOMPARE(result.error(), u"invalid_request"_s);
        }
        QCOMPARE(cli({ u"plasma-ambient://configure?min_resolution=screen"_s }).code, 0);
        QCOMPARE(state()[u"min_resolution"_s].toString(), u"screen"_s);
        const CliResult result
            = cli({ u"configure"_s, u"source=immich"_s, u"min_resolution=4k"_s, u"interval=5"_s });
        QCOMPARE(result.code, 0);
        QCOMPARE(result.result()[u"min_resolution"_s].toString(), u"4k"_s);
        QVERIFY(stopService());

        QVERIFY(startService());
        QCOMPARE(state()[u"min_resolution"_s].toString(), u"4k"_s);
        QTRY_VERIFY_WITH_TIMEOUT(state()[u"immich"_s][u"configured"_s].toBool(), 10000);
        QCOMPARE(cli({ u"start"_s }).code, 0);
        const QSet<QString> large { FakeImmich::uuid(1), FakeImmich::uuid(2) };
        QTRY_COMPARE_WITH_TIMEOUT(downloaded(immich), large, 30000);
        QTest::qWait(1000);
        QCOMPARE(downloaded(immich), large); // the small ones are never fetched
        // At full size: the originals.
        QSet<QByteArray> originals;
        for (const SeenRequest &request : immich.server.requests) {
            if (request.path().endsWith("/original"))
                originals.insert(request.path());
        }
        QCOMPARE(originals.size(), 2);
        QTRY_COMPARE_WITH_TIMEOUT(state()[u"pictures"_s].toObject(),
            (QJsonObject { { u"total"_s, 2 }, { u"eligible"_s, 2 }, { u"too_small"_s, 0 },
                { u"unknown_size"_s, 0 }, { u"not_panorama"_s, 0 }, { u"showing_all"_s, false } }),
            10000);
    }

    // Panoramas only and "Pan panoramas only": from the command line and a link, refused when
    // unknown, kept over a restart; with Immich only the panorama is fetched, and counted.
    void panoramasThroughTheCliLinksAndState()
    {
        FakeImmich immich;
        const auto asset = [](int n, QSize size) {
            FakeAsset a;
            a.id = FakeImmich::uuid(n);
            a.size = size;
            return a;
        };
        immich.assets = { asset(1, { 12000, 3000 }), asset(2, { 6000, 4000 }),
            asset(3, { 8000, 2000 }), asset(4, { 4000, 1800 }) };
        const QJsonObject secrets { { u"immich_url"_s, immich.base().toString() },
            { u"immich_api_key"_s, immich.key } };
        QVERIFY(writeFile(configDir() + u"/secrets.json"_s, QJsonDocument(secrets).toJson()));
        QFile::setPermissions(
            configDir() + u"/secrets.json"_s, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        QVERIFY(startService());
        QCOMPARE(state()[u"picture_shape"_s].toString(), u"any"_s);
        for (const QString &bad : { u"picture_shape=wide"_s, u"picture_shape="_s,
                 u"picture_shape=Panorama"_s, u"style=panoramas"_s }) {
            const CliResult result = cli({ u"configure"_s, bad });
            QCOMPARE(result.code, 1);
            QCOMPARE(result.error(), u"invalid_request"_s);
        }
        QCOMPARE(
            cli({ u"plasma-ambient://configure?picture_shape=panorama&style=panorama"_s }).code, 0);
        QCOMPARE(state()[u"picture_shape"_s].toString(), u"panorama"_s);
        QCOMPARE(state()[u"style"_s].toString(), u"panorama"_s);
        const CliResult result = cli({ u"configure"_s, u"source=immich"_s, u"min_resolution=4k"_s,
            u"picture_shape=panorama"_s, u"interval=5"_s });
        QCOMPARE(result.code, 0);
        QCOMPARE(result.result()[u"picture_shape"_s].toString(), u"panorama"_s);
        QVERIFY(stopService());

        QVERIFY(startService());
        QCOMPARE(state()[u"picture_shape"_s].toString(), u"panorama"_s);
        QCOMPARE(state()[u"style"_s].toString(), u"panorama"_s);
        QTRY_VERIFY_WITH_TIMEOUT(state()[u"immich"_s][u"configured"_s].toBool(), 10000);
        QCOMPARE(cli({ u"start"_s }).code, 0);
        // Only the 4K panorama: the other panorama is 2000 tall, the rest are no panoramas.
        const QSet<QString> wanted { FakeImmich::uuid(1) };
        QTRY_COMPARE_WITH_TIMEOUT(downloaded(immich), wanted, 30000);
        QTest::qWait(1000);
        QCOMPARE(downloaded(immich), wanted);
        // It shows (the only one kept), and the state counts it.
        QTRY_COMPARE_WITH_TIMEOUT(state()[u"pictures"_s].toObject(),
            (QJsonObject { { u"total"_s, 1 }, { u"eligible"_s, 1 }, { u"too_small"_s, 0 },
                { u"unknown_size"_s, 0 }, { u"not_panorama"_s, 0 }, { u"showing_all"_s, false } }),
            10000);
        QCOMPARE(session(), u"active"_s);
    }

    void idleStartsAndInputStops()
    {
        QVERIFY(startService());
        idle(true);
        QTRY_COMPARE_WITH_TIMEOUT(session(), u"active"_s, 10000);
        idle(false);
        QTRY_COMPARE_WITH_TIMEOUT(session(), u"idle"_s, 10000);
        // Disabled: idleness does not start it, a command still does.
        QCOMPARE(cli({ u"configure"_s, u"enabled=false"_s }).code, 0);
        idle(true);
        QCOMPARE(sessionAfter(1000), u"idle"_s);
        QCOMPARE(cli({ u"start"_s }).code, 0);
        QCOMPARE(session(), u"active"_s);
    }

    void videoPlayingBlocksAndMusicAllows()
    {
        FakeMprisPlayer video(u"vacuumtube"_s);
        video.status = u"Playing"_s;
        QVERIFY(video.publish());
        QVERIFY(startService());
        QCOMPARE(cli({ u"configure"_s, u"idle_timeout=30"_s }).code, 0);
        // Idle while the video plays, as on a film longer than the idle time.
        idle(true);
        QCOMPARE(sessionAfter(1500), u"idle"_s);
        // The video stops: the whole idle time runs again from now; it does not start at once.
        QElapsedTimer sinceStop;
        sinceStop.start();
        video.setStatus(u"Stopped"_s);
        QCOMPARE(sessionAfter(3000), u"idle"_s);
        QTRY_COMPARE_WITH_TIMEOUT(session(), u"active"_s, 40000);
        QVERIFY(sinceStop.elapsed() >= 30000);
        idle(false);
        QTRY_COMPARE_WITH_TIMEOUT(session(), u"idle"_s, 10000);

        FakeMprisPlayer music(u"sendspin"_s);
        music.status = u"Playing"_s;
        music.title = u"A song"_s;
        music.artists = { u"A band"_s };
        music.lengthUs = 180000000;
        QVERIFY(music.publish());
        QTest::qWait(500);
        idle(true);
        QTRY_COMPARE_WITH_TIMEOUT(session(), u"active"_s, 10000);
        // A video starting ends an idle session.
        video.setStatus(u"Playing"_s);
        QTRY_COMPARE_WITH_TIMEOUT(session(), u"idle"_s, 10000);
    }

    // A person's start takes the sound for as long as it shows; an idle start asks nothing. A
    // service that stops gives it back.
    void requestedSessionTakesTheSound()
    {
        const QString take
            = uR"(Begin ambient ambient_manual {"release_audio":true,"resume":true})"_s;
        FakeBridge bridge;
        bridge.released = { true };
        // Left behind: its End says that the service is done with its question at start-up.
        bridge.active = { { { u"id"_s, u"old"_s }, { u"owner"_s, u"ambient"_s } } };
        QVERIFY(bridge.publish());
        QVERIFY(startService());
        QTRY_COMPARE_WITH_TIMEOUT(bridge.calls, (QStringList { u"List"_s, u"End old"_s }), 10000);
        bridge.calls.clear();
        idle(true);
        QTRY_COMPARE_WITH_TIMEOUT(session(), u"active"_s, 10000);
        idle(false);
        QTRY_COMPARE_WITH_TIMEOUT(session(), u"idle"_s, 10000);
        QCOMPARE(bridge.calls, QStringList { });

        QCOMPARE(cli({ u"start"_s }).code, 0);
        QTRY_COMPARE_WITH_TIMEOUT(state()[u"sound"_s].toString(), u"free"_s, 10000);
        QCOMPARE(cli({ u"stop"_s }).code, 0);
        QTRY_COMPARE_WITH_TIMEOUT(bridge.calls, (QStringList { take, u"End i1"_s }), 10000);
        QVERIFY(state()[u"sound"_s].isNull());

        // Stopped while the bridge has not answered: nothing shows, and it is ended once.
        bridge.calls.clear();
        bridge.holdBegin = true;
        QCOMPARE(cli({ u"start"_s }).code, 0);
        QTRY_COMPARE_WITH_TIMEOUT(bridge.held(), 1, 10000);
        QCOMPARE(cli({ u"stop"_s }).code, 0);
        QCOMPARE(session(), u"idle"_s);
        QCOMPARE(bridge.held(), 1);
        bridge.holdBegin = false;
        bridge.release();
        QTRY_COMPARE_WITH_TIMEOUT(bridge.calls, (QStringList { take, u"End i2"_s }), 10000);

        bridge.calls.clear();
        QCOMPARE(cli({ u"start"_s }).code, 0);
        QTRY_COMPARE_WITH_TIMEOUT(state()[u"sound"_s].toString(), u"free"_s, 10000);
        QVERIFY(stopService());
        QCOMPARE(bridge.calls, (QStringList { take, u"End i3"_s }));
    }

    void glanceFullscreenBlocks()
    {
        FakeComponent glance(u"org.bigscreen.Glance"_s);
        glance.state = u"fullscreen"_s;
        QVERIFY(glance.publish());
        QVERIFY(startService());
        idle(true);
        QCOMPARE(sessionAfter(1500), u"idle"_s);
        // Glance steps back: the idle time runs again from now, but `start` works at once.
        glance.setState(u"passive"_s);
        QCOMPARE(sessionAfter(1500), u"idle"_s);
        QCOMPARE(cli({ u"start"_s }).code, 0);
        QCOMPARE(session(), u"active"_s);
        // A manual start overrides Glance.
        QCOMPARE(cli({ u"stop"_s }).code, 0);
        QCOMPARE(session(), u"idle"_s);
        glance.setState(u"interactive"_s);
        QCOMPARE(cli({ u"start"_s }).code, 0);
        QCOMPARE(session(), u"active"_s);
    }

    void assistBusyBlocks()
    {
        FakeComponent assist(u"org.bigscreen.Assist"_s);
        assist.state = u"listening"_s;
        QVERIFY(assist.publish());
        QVERIFY(startService());
        idle(true);
        QCOMPARE(sessionAfter(1500), u"idle"_s);
        // Assist goes away: an absent peer counts as idle, and the idle time runs again from now.
        assist.unpublish();
        QCOMPARE(sessionAfter(1500), u"idle"_s);
        QCOMPARE(cli({ u"start"_s }).code, 0);
        QCOMPARE(session(), u"active"_s);
    }

    void lockStopsAndRefusesStart()
    {
        FakeScreenSaver screenSaver;
        QVERIFY(screenSaver.publish());
        QVERIFY(startService());
        QCOMPARE(cli({ u"start"_s }).code, 0);
        QCOMPARE(session(), u"active"_s);
        screenSaver.setActive(true);
        QTRY_COMPARE_WITH_TIMEOUT(session(), u"idle"_s, 10000);
        const CliResult refused = cli({ u"start"_s });
        QCOMPARE(refused.code, 1);
        QCOMPARE(refused.error(), u"locked"_s);
        // The settings window is refused too, with the contract's Error.Locked.
        const CliResult settings = cli({ u"settings"_s });
        QCOMPARE(settings.code, 1);
        QCOMPARE(settings.err, u"plasma-ambient: the session is locked\n"_s);
        screenSaver.setActive(false);
        QTRY_COMPARE_WITH_TIMEOUT(cli({ u"start"_s }).code, 0, 10000);
        QCOMPARE(session(), u"active"_s);
    }

    void offlinePlaysFromCacheThenFallback()
    {
        // Online: a scenic picture arrives in the cache and on screen.
        FakeScenic scenic;
        writeEndpoints(scenic.endpoints());
        QVERIFY(startService());
        QCOMPARE(cli({ u"start"_s }).code, 0);
        QTRY_VERIFY_WITH_TIMEOUT(state()[u"current"_s].isObject(), 20000);
        QVERIFY(stopService());
        QVERIFY(!QDir(cacheDir()).isEmpty());

        // Offline: the cache plays.
        writeOfflineEndpoints();
        QVERIFY(startService());
        QCOMPARE(cli({ u"start"_s }).code, 0);
        QTRY_VERIFY_WITH_TIMEOUT(state()[u"current"_s].isObject(), 10000);
        const QJsonObject current = state()[u"current"_s].toObject();
        QCOMPARE(current[u"kind"_s].toString(), u"image"_s);
        QVERIFY(!current[u"attribution"_s].toString().isEmpty());
        QVERIFY(stopService());

        // Offline with an empty cache: the gradient, still running, nothing current.
        QVERIFY(QDir(cacheDir()).removeRecursively());
        QVERIFY(startService());
        QCOMPARE(cli({ u"start"_s }).code, 0);
        QTest::qWait(2000);
        const QJsonObject fallback = state();
        QCOMPARE(fallback[u"state"_s].toString(), u"active"_s);
        QVERIFY(fallback[u"current"_s].isNull());
    }

    void immichAnyVersusAll_filterServer() { anyVersusAll(FakeImmich::Shape::Filter); }
    void immichAnyVersusAll_flatServer() { anyVersusAll(FakeImmich::Shape::Flat); }

    void secondInstanceExits()
    {
        QVERIFY(startService());
        QProcess second;
        second.setProcessEnvironment(environment());
        second.start(kServiceBinary, { });
        QVERIFY(second.waitForFinished(15000));
        QCOMPARE(second.exitCode(), 3);
        QVERIFY(second.readAllStandardError().contains("already owned"));
        QCOMPARE(session(), u"idle"_s);
    }

    void sigtermExitsCleanly()
    {
        QVERIFY(startService());
        QCOMPARE(cli({ u"start"_s }).code, 0);
        QVERIFY(stopService());
        QVERIFY(!registered());
    }

    // Motion scenery: set with configure, streamed through memory while a session shows it, and
    // credited in get_state; nothing is written anywhere; with the host gone, the photos.
    void motionSceneryStreamsWithoutFilesAndFallsBack()
    {
        // tests/fixtures/scenery/tiny.webm: 3 s of ffmpeg's testsrc2, 320x180, VP9.
        QFile tiny(QStringLiteral(AMBIENT_FIXTURES "/scenery/tiny.webm"));
        QVERIFY(tiny.open(QIODevice::ReadOnly));
        const QByteArray footage = tiny.readAll();
        FakeHttp host;
        bool down = false;
        host.setHandler([&](const SeenRequest &request) -> std::optional<Response> {
            if (down)
                return Response { 503, "down" };
            return rangedFile("/tiny.webm", footage)(request);
        });
        const QJsonObject copy { { u"url"_s, host.url(u"/tiny.webm"_s).toString() },
            { u"codec"_s, u"vp9"_s }, { u"width"_s, 320 }, { u"height"_s, 180 },
            { u"bytes"_s, double(footage.size()) } };
        const QJsonObject scene { { u"id"_s, u"brook"_s }, { u"title"_s, u"A brook"_s },
            { u"place"_s, u"Somewhere"_s }, { u"kind"_s, u"stream"_s },
            { u"creator"_s, u"Someone"_s }, { u"licence"_s, u"CC0"_s },
            { u"licence_url"_s, u"https://creativecommons.org/publicdomain/zero/1.0/"_s },
            { u"source_url"_s, u"https://commons.wikimedia.org/wiki/File:Brook.webm"_s },
            { u"thumbnail"_s, host.url(u"/thumb.jpg"_s).toString() }, { u"duration"_s, 3.0 },
            { u"fps"_s, 10.0 }, { u"renditions"_s, QJsonArray { copy } } };
        QVERIFY(writeFile(path(u"scenery.json"_s),
            QJsonDocument(QJsonObject { { u"format"_s, 1 }, { u"verified"_s, u"2026-12-09"_s },
                              { u"scenes"_s, QJsonArray { scene } } })
                .toJson()));
        ambient::Endpoints endpoints;
        endpoints.commons = QUrl(u"http://127.0.0.1:9/w/api.php"_s);
        endpoints.nasa = QUrl(u"http://127.0.0.1:9/nasa"_s);
        endpoints.downloadOrigins = { host.origin() };
        writeEndpoints(endpoints);
        QVERIFY(QDir().mkpath(path(u"tmp"_s)));
        m_env.insert(u"PLASMA_AMBIENT_SCENERY"_s, path(u"scenery.json"_s));
        m_env.insert(u"TMPDIR"_s, path(u"tmp"_s));
        QVERIFY(startService());
        const QHash<QString, qint64> before = filesInHome();

        QJsonObject now = state();
        QCOMPARE(now[u"scenery"_s].toString(), u"photos"_s);
        QCOMPARE(now[u"footage"_s].toObject(),
            (QJsonObject { { u"available"_s, false }, { u"scene"_s, u"brook"_s },
                { u"offline"_s, QJsonArray() } }));
        CliResult result = cli({ u"configure"_s, u"scenery=motion"_s });
        QCOMPARE(result.code, 0);
        QCOMPARE(result.result()[u"scenery"_s].toString(), u"motion"_s);
        QCOMPARE(state()[u"footage"_s][u"available"_s].toBool(), true);
        // The scene and downloads are the settings window's only.
        result = cli({ u"configure"_s, u"scene=brook"_s });
        QCOMPARE(result.code, 2);
        QVERIFY(result.err.contains(u"unknown setting: scene"_s));

        // A session plays it; it stays smooth for a while (it loops).
        QCOMPARE(cli({ u"start"_s }).code, 0);
        QCOMPARE(session(), u"active"_s);
        QTRY_COMPARE_WITH_TIMEOUT(state()[u"current"_s][u"kind"_s].toString(), u"video"_s, 10000);
        now = state();
        QCOMPARE(now[u"current"_s][u"title"_s].toString(), u"A brook"_s);
        QCOMPARE(
            now[u"current"_s][u"attribution"_s].toString(), u"Someone · CC0 · Wikimedia Commons"_s);
        QTRY_VERIFY_WITH_TIMEOUT(host.count("/tiny.webm") >= 1, 10000);
        QTest::qWait(25000); // past the start time and two windows of the smoothness check
        now = state();
        QCOMPARE(now[u"current"_s][u"kind"_s].toString(), u"video"_s);
        QCOMPARE(now[u"footage"_s][u"available"_s].toBool(), true);
        QCOMPARE(host.count("/tiny.webm"), 1); // the loop comes from memory
        QCOMPARE(cli({ u"stop"_s }).code, 0);

        // Not one video file, nor any piece of the footage in another file, anywhere: not from
        // Ambient, not from Qt Multimedia or FFmpeg. (The GPU driver may keep its shader cache.)
        QStringList written;
        const QHash<QString, qint64> after = filesInHome();
        for (auto it = after.cbegin(); it != after.cend(); ++it) {
            if (before.value(it.key(), -1) == it.value())
                continue;
            written.append(it.key().mid(m_home->path().size()));
            QVERIFY2(!isVideo(it.key()), qPrintable(it.key()));
            QFile file(it.key());
            QVERIFY(file.open(QIODevice::ReadOnly));
            const QByteArray content = file.readAll();
            for (qsizetype at = 1024; at + 256 < footage.size(); at += 4096)
                QVERIFY2(!content.contains(footage.mid(at, 256)), qPrintable(it.key()));
        }
        qInfo().noquote() << "written while streaming:" << written.join(u", "_s);

        // The host is gone: the photos, and footage is not available for now.
        down = true;
        QCOMPARE(cli({ u"start"_s }).code, 0);
        QTRY_VERIFY_WITH_TIMEOUT(!state()[u"footage"_s][u"available"_s].toBool(), 10000);
        QCOMPARE(session(), u"active"_s);
        QVERIFY(state()[u"current"_s][u"kind"_s].toString() != u"video"_s);
    }

    void aReleaseBuiltHereSaysSoOnTheCommandLine()
    {
        QVERIFY(startService());
        QVERIFY(!state().contains(u"built_here"_s));
        QVERIFY(writeFile(path(u"data/plasma-ambient/releases/"_s + QStringLiteral(AMBIENT_VERSION)
                              + u"/share/plasma-ambient/BUILT_HERE"_s),
            "they do not fit this system: x\n"));
        QCOMPARE(state()[u"built_here"_s].toString(), u"they do not fit this system: x"_s);
        QCOMPARE(session(), u"idle"_s); // the rest is as the service says it
    }

    void theSettingsWindowShowsWhatTheUpdaterDid_data()
    {
        QTest::addColumn<bool>("built");
        QTest::addColumn<int>("overscan");
        QTest::newRow("released") << false << 0;
        QTest::newRow("built-here-0") << true << 0;
        QTest::newRow("built-here-5") << true << 5;
        QTest::newRow("built-here-10") << true << 10;
    }

    // The real window of the real service, opened by the command line and walked with keys, over
    // the files that the installer and the updater leave.
    void theSettingsWindowShowsWhatTheUpdaterDid()
    {
        QFETCH(const bool, built);
        QFETCH(const int, overscan);
        const QString data = path(u"data/plasma-ambient"_s);
        const QString misfit
            = u"they do not fit this system: plasma-ambient: it is for glibc and this "
              "system has musl; plasma-ambient-service: it is for glibc and this "
              "system has musl"_s;
        const QString result = built ? u"v0.3.0 cannot be installed here: the released programs "
                                       u"cannot be used (%1), and the "
                                       "build failed. It is built again only for Update now, "
                                       "plasma-ambient update or a newer "
                                       "release."_s.arg(misfit)
                                     : u"Up to date (latest: v0.2.0)"_s;
        if (built)
            QVERIFY(writeFile(data + u"/releases/"_s + QStringLiteral(AMBIENT_VERSION)
                    + u"/share/plasma-ambient/BUILT_HERE"_s,
                misfit.toUtf8() + '\n'));
        QVERIFY(writeFile(data + u"/update-state.json"_s,
            ambient::updateRecordToJson({ u"2026-12-06T04:51:00Z"_s, result, { }, { } })));
        // A television's screen; the plugin and its socket.
        QVERIFY(writeFile(path(u"screen.json"_s),
            R"({"screens": [{"name": "tv", "x": 0, "y": 0, "width": 1920, "height": 1080,
                "logicalDpi": 96, "logicalBaseDpi": 96, "dpr": 1}]})"));
        m_env.insert(u"QT_QPA_PLATFORM"_s, u"offscreen:configfile="_s + path(u"screen.json"_s));
        m_env.insert(
            u"QT_PLUGIN_PATH"_s, QStringLiteral(AMBIENT_BINARY_DIR "/tests/integration/plugins"));
        m_env.insert(u"QT_QPA_GENERIC_PLUGINS"_s, u"windowprobe:"_s + path(u"probe"_s));

        QVERIFY(startService());
        QCOMPARE(cli({ u"configure"_s, u"motion=none"_s, u"overscan=%1"_s.arg(overscan) }).code, 0);
        QVERIFY(look().isEmpty()); // there is no window yet
        QCOMPARE(cli({ u"settings"_s }).code, 0);
        QTRY_VERIFY(look()[u"focus"_s].toBool());
        QVERIFY(named(look(), u"settingsUpdateInfo"_s).isEmpty());
        // Down to Advanced, the last section, and into its rows.
        look({ Qt::Key_Down, Qt::Key_Down, Qt::Key_Down, Qt::Key_Down, Qt::Key_Right });
        QTRY_VERIFY(!named(look(), u"settingsUpdateInfo"_s).isEmpty());

        const QJsonObject window = settledLook();
        const QString pictures = qEnvironmentVariable("AMBIENT_SCREENSHOTS");
        if (!pictures.isEmpty())
            look({ }, u"%1/service-%2.png"_s.arg(pictures, QLatin1String(QTest::currentDataTag())));
        QCOMPARE(window[u"width"_s].toInt(), 1920);
        QCOMPARE(window[u"height"_s].toInt(), 1080);
        QStringList texts;
        QStringList cut;
        for (const QJsonValue &item : window[u"items"_s].toArray()) {
            if (item[u"in"_s].toString() != u"settingsUpdateInfo"_s)
                continue;
            texts.append(item[u"text"_s].toString());
            if (item[u"ellipsis"_s].toBool())
                cut.append(texts.last());
        }
        const QString version = QStringLiteral(AMBIENT_VERSION);
        QVERIFY2(texts.contains(built ? version + u", built here"_s : version),
            qPrintable(texts.join(u'|')));
        QCOMPARE(texts.filter(result).size(), 1);
        // Only the long record ends in an ellipsis, and the card above the hint bar.
        QCOMPARE(cut, built ? texts.filter(result) : QStringList());
        const QJsonObject card = named(window, u"settingsUpdateInfo"_s);
        const QJsonObject hint = named(window, u"settingsHint"_s);
        QVERIFY(!hint.isEmpty());
        const double bottom = card[u"y"_s].toDouble() + card[u"height"_s].toDouble();
        QVERIFY2(bottom <= hint[u"y"_s].toDouble(),
            qPrintable(u"%1 > %2"_s.arg(bottom).arg(hint[u"y"_s].toDouble())));
    }

    void getStateOverTheBusMatchesTheContractKeys()
    {
        QVERIFY(startService());
        QDBusMessage call = QDBusMessage::createMethodCall(
            kName, u"/org/bigscreen/Ambient"_s, kName, u"Execute"_s);
        call << uR"({"id":"e2e-1","command":"get_state"})"_s;
        const QDBusMessage reply = QDBusConnection::sessionBus().call(call, QDBus::BlockWithGui);
        QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
        const QJsonObject answer
            = QJsonDocument::fromJson(reply.arguments().constFirst().toString().toUtf8()).object();
        QCOMPARE(answer[u"id"_s].toString(), u"e2e-1"_s);
        QCOMPARE(answer[u"ok"_s].toBool(), true);
        const QJsonObject result = answer[u"result"_s].toObject();
        QStringList keys = result.keys();
        keys.sort();
        QStringList contract { u"protocol"_s, u"component"_s, u"version"_s, u"ready"_s, u"state"_s,
            u"capabilities"_s, u"enabled"_s, u"source"_s, u"collection"_s, u"collections"_s,
            u"style"_s, u"interval"_s, u"show_clock"_s, u"show_date"_s, u"show_music"_s,
            u"idle_timeout"_s, u"immich"_s, u"current"_s,
            // Beyond the contract, which allows more keys: the burn-in protection.
            u"burn_in_protection"_s, u"clock_position"_s, u"text_color"_s, u"relocate_minutes"_s,
            // and the picture quality, with the kept pictures it leaves.
            u"min_resolution"_s, u"picture_shape"_s, u"pictures"_s,
            // and the motion scenery: the setting and what footage there is.
            u"scenery"_s, u"footage"_s,
            // and taking the sound for a requested session.
            u"features"_s, u"sound"_s };
        contract.sort();
        QCOMPARE(keys, contract);
        QStringList immichKeys = result[u"immich"_s].toObject().keys();
        immichKeys.sort();
        QCOMPARE(immichKeys,
            (QStringList { u"albums"_s, u"configured"_s, u"connected"_s, u"favorites"_s,
                u"people"_s, u"people_match"_s }));
        QCOMPARE(result[u"component"_s].toString(), u"ambient"_s);
        QCOMPARE(result[u"protocol"_s].toInt(), 1);
        QCOMPARE(result[u"version"_s].toString(), QStringLiteral(AMBIENT_VERSION));
        QCOMPARE(result[u"ready"_s].toBool(), true);
        // The properties agree.
        QDBusMessage get = QDBusMessage::createMethodCall(
            kName, u"/org/bigscreen/Ambient"_s, u"org.freedesktop.DBus.Properties"_s, u"GetAll"_s);
        get << kName;
        const QDBusMessage properties
            = QDBusConnection::sessionBus().call(get, QDBus::BlockWithGui);
        const QVariantMap map = qdbus_cast<QVariantMap>(properties.arguments().constFirst());
        QCOMPARE(map.value(u"State"_s).toString(), u"idle"_s);
        QCOMPARE(map.value(u"Version"_s).toString(), QStringLiteral(AMBIENT_VERSION));
        QCOMPARE(map.value(u"Protocol"_s).toInt(), 1);
    }
};

QTEST_GUILESS_MAIN(TestEndToEnd)
#include "test_endtoend.moc"
