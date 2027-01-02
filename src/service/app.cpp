#include "app.h"

#include "activation.h"
#include "ambientwindow.h"
#include "bridgeclient.h"
#include "controller.h"
#include "dbusendpoint.h"
#include "httpclient.h"
#include "idleprobe.h"
#include "immich.h"
#include "immichclient.h"
#include "mediacache.h"
#include "motionscenery.h"
#include "mpriswatcher.h"
#include "namewatcher.h"
#include "offlinestore.h"
#include "resolution.h"
#include "scenethumbnails.h"
#include "scenicclient.h"
#include "settingsstore.h"
#include "settingswindow.h"
#include "slideshow.h"
#include "streamrelay.h"
#include "updates.h"
#include "viewbridge.h"
#include "waylandidlenotifier.h"

#ifdef AMBIENT_TEST_HOOKS
#include "fifoidlesource.h"
#endif

#include <QFile>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QScreen>
#include <QSocketNotifier>
#include <QTemporaryDir>
#include <QTextStream>

#include <csignal>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>

Q_LOGGING_CATEGORY(lcService, "ambient.service")

namespace ambient {

namespace {

int signalPipe[2] = { -1, -1 };

void onSignal(int)
{
    const char byte = 1;
    // Nothing can be done about a failed write in a signal handler.
    [[maybe_unused]] const auto written = ::write(signalPipe[0], &byte, 1);
}

// SIGTERM and SIGINT call `stop` from the event loop, so the process exits through main and its
// coverage counters and files are written.
void onSignals(QCoreApplication &app, const std::function<void()> &stop)
{
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, signalPipe) == 0) {
        auto *notifier = new QSocketNotifier(signalPipe[1], QSocketNotifier::Read, &app);
        QObject::connect(notifier, &QSocketNotifier::activated, &app, [stop] {
            char byte = 0;
            [[maybe_unused]] const auto read = ::read(signalPipe[1], &byte, 1);
            qCInfo(lcService) << "stopping on a signal";
            stop();
        });
        struct sigaction action = { };
        action.sa_handler = onSignal;
        sigemptyset(&action.sa_mask);
        action.sa_flags = SA_RESTART;
        sigaction(SIGTERM, &action, nullptr);
        sigaction(SIGINT, &action, nullptr);
    }
}

// The compositor's idle notifications; in a test build, PLASMA_AMBIENT_IDLE_FIFO instead.
std::unique_ptr<IdleSource> makeIdleSource()
{
#ifdef AMBIENT_TEST_HOOKS
    const QString fifo = qEnvironmentVariable("PLASMA_AMBIENT_IDLE_FIFO");
    if (!fifo.isEmpty())
        return std::make_unique<FifoIdleSource>(fifo);
#endif
    return std::make_unique<WaylandIdleNotifier>();
}

int usage()
{
    QTextStream(stderr) << "usage: plasma-ambient-service [--version | --self-check | "
                           "--probe-idle <1..3600> | --screenshot DIR]\n";
    return kExitUsage;
}

// Renders the settings window's pages into `directory`, offscreen, with a fresh configuration:
// nothing of the user's settings is read or written.
int runScreenshots(const QString &directory, QTextStream &out)
{
    QTemporaryDir temp;
    SettingsStore store(temp.filePath(QStringLiteral("config")));
    Controller controller(store, QStringLiteral(AMBIENT_VERSION));
    HttpClient http;
    ImmichClient immich(http, systemRandom);
    // No cache and no Immich client to tell: the configuration is thrown away afterwards.
    // Nothing of the television's updates: no bus, and the temporary folder.
    Updates updates(QDBusConnection(QString()), QDBusConnection(QString()), temp.path(),
        QStringLiteral(AMBIENT_VERSION));
    SettingsWindow window(
        controller, store, immich, updates, { { }, [] { return qint64(0); }, { }, { } });
    const QStringList files = window.screenshots(directory);
    for (const QString &file : files)
        out << file << '\n';
    return files.isEmpty() ? kExitFailure : kExitOk;
}

} // namespace

Endpoints endpointsFromEnvironment()
{
    const QString path = qEnvironmentVariable("PLASMA_AMBIENT_ENDPOINTS");
    if (path.isEmpty())
        return { };
    QFile file(path);
    QString problem = QStringLiteral("cannot be read");
    const std::optional<Endpoints> endpoints
        = file.open(QIODevice::ReadOnly) ? parseEndpoints(file.readAll(), &problem) : std::nullopt;
    if (!endpoints) {
        qCWarning(lcService).noquote()
            << "PLASMA_AMBIENT_ENDPOINTS" << problem << "; the defaults are used";
        return { };
    }
    qCWarning(lcService) << "using the endpoints of PLASMA_AMBIENT_ENDPOINTS";
    return *endpoints;
}

App::App(const QString &configDirectory, const QString &cacheDirectory, QDBusConnection bus,
    QDBusConnection system, const QString &updateDirectory, QObject *parent)
    : QObject(parent), m_bus(bus), m_endpoints(endpointsFromEnvironment()),
      m_store(std::make_unique<SettingsStore>(configDirectory)),
      m_controller(std::make_unique<Controller>(*m_store, QStringLiteral(AMBIENT_VERSION))),
      m_endpoint(std::make_unique<DBusEndpoint>(*m_controller, bus)),
      m_clock(std::make_unique<SystemClock>()),
      m_bridge(std::make_unique<ViewBridge>(*m_clock, systemRandom)),
      m_window(std::make_unique<AmbientWindow>(*m_controller, *m_bridge)),
      m_http(std::make_unique<HttpClient>()),
      m_cache(std::make_unique<MediaCache>(cacheDirectory, *m_clock)),
      m_scenic(std::make_unique<ScenicClient>(*m_http, m_endpoints)),
      m_immich(std::make_unique<ImmichClient>(*m_http, systemRandom)),
      m_slideshow(std::make_unique<Slideshow>(
          *m_cache, *m_scenic, *m_immich, *m_bridge, *m_controller, *m_clock, systemRandom)),
      m_catalogue(loadCatalogue(m_endpoints.downloadOrigins)),
      m_relay(std::make_unique<StreamRelay>(m_endpoints.downloadOrigins)),
      m_offline(std::make_unique<OfflineStore>(
          (updateDirectory.isEmpty() ? Updates::defaultDataDir() : updateDirectory)
              + QStringLiteral("/offline-scenery"),
          *m_clock, m_endpoints.downloadOrigins)),
      m_scenery(std::make_unique<MotionScenery>(
          m_catalogue, *m_relay, *m_offline, *m_bridge, *m_controller, *m_clock)),
      m_thumbnails(std::make_unique<SceneThumbnails>(*m_http, m_catalogue)),
      m_idle(makeIdleSource()),
      m_activation(std::make_unique<Activation>(*m_controller, *m_idle, *m_clock, bus)),
      m_updates(std::make_unique<Updates>(bus, system,
          updateDirectory.isEmpty() ? Updates::defaultDataDir() : updateDirectory,
          QStringLiteral(AMBIENT_VERSION))),
      m_settingsWindow(
          std::make_unique<SettingsWindow>(*m_controller, *m_store, *m_immich, *m_updates,
              SettingsHooks { [this](const Secrets &secrets) { applySecrets(secrets); },
                  [this] { return m_cache->totalBytes(); }, [this] { m_slideshow->clearCache(); },
                  [this] { return m_slideshow->screenPixels(); }, m_scenery.get(),
                  m_thumbnails.get() })),
      m_bridgeWatcher(std::make_unique<NameWatcher>(QString::fromLatin1(kBridgeService), bus))
{
    m_settingsWindow->setBridgePresent(m_bridgeWatcher->present());
    connect(m_bridgeWatcher.get(), &NameWatcher::presentChanged, m_settingsWindow.get(),
        &SettingsWindow::setBridgePresent);
    m_cache->load();
    m_offline->load();
    const auto applySettings = [this] {
        m_bridge->setSettings(m_controller->settings());
        m_slideshow->setSettings(m_controller->settings());
        m_scenery->setSettings(m_controller->settings());
    };
    applySettings();
    connect(m_controller.get(), &Controller::settingsChanged, this, applySettings);
    connect(m_immich.get(), &ImmichClient::connectedChanged, this, [this](bool connected) {
        m_controller->setImmichStatus(m_immich->configured(), connected);
    });
    applySecrets(m_store->loadSecrets());
    // Motion scenery decides first; the photos show when it does not play.
    connect(m_controller.get(), &Controller::sessionChanged, this, [this](Session session) {
        m_scenery->setActive(session != Session::None);
        m_slideshow->setActive(session != Session::None && m_scenery->showsPhotos());
    });
    connect(m_controller.get(), &Controller::sessionDecided, this, [this](Session session) {
        // A session that ends with the service is not the moment to install a release.
        if (!m_controller->stopping())
            m_updates->sessionChanged(session);
    });
    connect(m_scenery.get(), &MotionScenery::photosWanted, this, [this](bool photos) {
        m_slideshow->setActive(m_controller->shown() != Session::None && photos);
    });
    connect(m_controller.get(), &Controller::nextRequested, this, [this] { m_slideshow->next(); });
    connect(m_window.get(), &AmbientWindow::exposedChanged, this,
        [this](bool exposed) { m_slideshow->setExposed(exposed); });
    connect(
        m_bridge.get(), &ViewBridge::pictureFailed, this, [this] { m_slideshow->pictureFailed(); });
    connect(m_bridge.get(), &ViewBridge::videoUnavailable, this,
        [this] { m_slideshow->setVideoSupported(false); });
    // Asking for the settings is the user at the television: a session ends.
    connect(m_endpoint.get(), &DBusEndpoint::openSettingsRequested, this, [this] {
        if (m_settingsWindow->open())
            m_controller->endByInput();
    });
    connect(m_activation.get(), &Activation::lockedChanged, this, [this](bool locked) {
        if (locked)
            m_settingsWindow->close();
    });
    // Nobody sees the window, and the scene it may be playing would take the GPU from the film.
    connect(m_activation.get(), &Activation::displayTakenChanged, this, [this](bool taken) {
        if (taken)
            m_settingsWindow->close();
    });
    connect(&m_activation->players(), &MprisWatcher::changed, this,
        [this] { m_bridge->setTracks(m_activation->players().tracks()); });
    connect(m_slideshow.get(), &Slideshow::countsChanged, this,
        [this] { m_controller->setPictureCounts(m_slideshow->counts()); });
    m_controller->setPictureCounts(m_slideshow->counts());
    connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this, &App::watchScreen);
    watchScreen(QGuiApplication::primaryScreen());
}

void App::watchScreen(QScreen *screen)
{
    const auto follow = [this, screen] {
        const QSize pixels
            = screen ? physicalPixels(screen->size(), screen->devicePixelRatio()) : QSize();
        m_slideshow->setScreenPixels(pixels);
        m_scenery->setScreenPixels(pixels);
    };
    follow();
    disconnect(m_screenGeometry);
    if (screen)
        m_screenGeometry = connect(screen, &QScreen::geometryChanged, this, follow);
}

App::~App()
{
    // The windows go first: a window that is showing reports on its way out that it is hidden,
    // and the parts that react to that must still exist.
    m_settingsWindow.reset();
    m_window.reset();
}

void App::applySecrets(const Secrets &secrets)
{
    QString problem;
    const QUrl server
        = secrets.configured() ? normaliseServerUrl(secrets.immichUrl, &problem) : QUrl();
    if (!problem.isEmpty())
        qCWarning(lcService).noquote() << "the stored Immich address is not usable:" << problem;
    m_immich->setServer(server, server.isEmpty() ? QString() : secrets.immichApiKey);
    m_slideshow->setImmichServer(server);
    m_controller->setImmichStatus(m_immich->configured(), m_immich->connected());
}

int App::start()
{
    if (!m_endpoint->publish()) {
        QTextStream(stderr) << "plasma-ambient-service: " << kServiceName
                            << " is already owned on the session bus\n";
        return kExitAlreadyRunning;
    }
    m_interruptions = std::make_unique<BridgeClient>(m_bus);
    m_controller->useBridge(*m_interruptions);
    qCInfo(lcService) << "running, version" << AMBIENT_VERSION;
    return kExitOk;
}

void App::shutdown(std::function<void()> done)
{
    m_controller->shutdown(std::move(done));
}

int run(int argc, char **argv)
{
    QTextStream out(stdout);
    const QString first = argc >= 2 ? QString::fromLocal8Bit(argv[1]) : QString();
    if (argc == 2 && first == QLatin1String("--version")) {
        out << "plasma-ambient-service " << AMBIENT_VERSION << '\n';
        return kExitOk;
    }
    int seconds = 0;
    const bool screenshots = argc == 3 && first == QLatin1String("--screenshot");
    if (screenshots) {
        // Never on the television's display.
        qputenv("QT_QPA_PLATFORM", "offscreen");
        qputenv("QT_QUICK_BACKEND", "software");
    } else if (argc == 3 && first == QLatin1String("--probe-idle")) {
        bool ok = false;
        seconds = QString::fromLocal8Bit(argv[2]).toInt(&ok);
        if (!ok || seconds < 1 || seconds > 3600)
            return usage();
    } else if (argc != 1 && !(argc == 2 && first == QLatin1String("--self-check"))) {
        return usage();
    }

    int qtArgc = 1;
    QGuiApplication app(qtArgc, argv);
    if (seconds > 0)
        return runIdleProbe(seconds, out);
    if (screenshots)
        return runScreenshots(QString::fromLocal8Bit(argv[2]), out);
    if (first == QLatin1String("--self-check")) {
        QString problem = AmbientWindow::checkView();
        if (problem.isEmpty())
            problem = SettingsWindow::checkView();
        out << "plasma-ambient-service " << AMBIENT_VERSION << ", Qt " << qVersion() << ", view "
            << (problem.isEmpty() ? QStringLiteral("loads") : problem) << '\n';
        return problem.isEmpty() ? kExitOk : kExitFailure;
    }
    app.setQuitOnLastWindowClosed(false);
    App *running = nullptr;
    // A second signal does not wait for the bridge: nothing is held any more.
    onSignals(app, [&running] { running->shutdown([] { QCoreApplication::quit(); }); });
    App service(SettingsStore::defaultDirectory(), MediaCache::defaultDirectory(),
        QDBusConnection::sessionBus(), QDBusConnection::systemBus());
    running = &service;
    const int code = service.start();
    if (code != kExitOk)
        return code;
    return app.exec();
}

} // namespace ambient
