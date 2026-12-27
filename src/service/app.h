// The service process: wires the parts together and runs until SIGTERM or SIGINT.
#pragma once

#include "endpoints.h"
#include "scenery.h"

#include <QDBusConnection>
#include <QObject>
#include <QString>

#include <functional>
#include <memory>

class QScreen;

namespace ambient {

class Activation;
class AmbientWindow;
class BridgeClient;
class HttpClient;
class IdleSource;
class ImmichClient;
class MediaCache;
class MotionScenery;
class OfflineStore;
class SceneThumbnails;
class StreamRelay;
class NameWatcher;
class ScenicClient;
class SettingsWindow;
class Slideshow;
class Controller;
class DBusEndpoint;
class SettingsStore;
struct Secrets;
class SystemClock;
class Updates;
class ViewBridge;

inline constexpr int kExitOk = 0;
inline constexpr int kExitFailure = 1;
inline constexpr int kExitUsage = 2;
inline constexpr int kExitAlreadyRunning = 3;

class App : public QObject {
    Q_OBJECT
public:
    // `system`: the system bus, for logind's wake signal; tests leave it disconnected.
    App(const QString &configDirectory, const QString &cacheDirectory, QDBusConnection bus,
        QDBusConnection system = QDBusConnection(QString()),
        const QString &updateDirectory = QString(), QObject *parent = nullptr);
    ~App() override;

    // Brings the service up. Returns kExitOk, or the exit code when it cannot run.
    int start();
    // Ends the session and gives the sound back; `done` when the service may exit.
    void shutdown(std::function<void()> done);

    Controller &controller() const { return *m_controller; }
    DBusEndpoint &endpoint() const { return *m_endpoint; }
    ViewBridge &bridge() const { return *m_bridge; }
    AmbientWindow &window() const { return *m_window; }
    Slideshow &slideshow() const { return *m_slideshow; }
    Activation &activation() const { return *m_activation; }
    ImmichClient &immich() const { return *m_immich; }
    SettingsWindow &settingsWindow() const { return *m_settingsWindow; }
    MediaCache &cache() const { return *m_cache; }
    MotionScenery &scenery() const { return *m_scenery; }
    Updates &updates() const { return *m_updates; }

    // A new Immich server and key (or none): the client and the slideshow follow.
    void applySecrets(const Secrets &secrets);

private:
    // The output whose physical pixel size min_resolution = screen compares with: the primary
    // screen, followed as it changes.
    void watchScreen(QScreen *screen);
    QMetaObject::Connection m_screenGeometry;

    QDBusConnection m_bus;
    Endpoints m_endpoints;
    std::unique_ptr<SettingsStore> m_store;
    std::unique_ptr<Controller> m_controller;
    std::unique_ptr<DBusEndpoint> m_endpoint;
    std::unique_ptr<SystemClock> m_clock;
    std::unique_ptr<ViewBridge> m_bridge;
    std::unique_ptr<AmbientWindow> m_window;
    std::unique_ptr<HttpClient> m_http;
    std::unique_ptr<MediaCache> m_cache;
    std::unique_ptr<ScenicClient> m_scenic;
    std::unique_ptr<ImmichClient> m_immich;
    std::unique_ptr<Slideshow> m_slideshow;
    Catalogue m_catalogue;
    std::unique_ptr<StreamRelay> m_relay;
    std::unique_ptr<OfflineStore> m_offline;
    std::unique_ptr<MotionScenery> m_scenery;
    std::unique_ptr<SceneThumbnails> m_thumbnails;
    std::unique_ptr<IdleSource> m_idle;
    std::unique_ptr<Activation> m_activation;
    std::unique_ptr<Updates> m_updates;
    std::unique_ptr<SettingsWindow> m_settingsWindow;
    std::unique_ptr<NameWatcher> m_bridgeWatcher;
    // Only once the bus name is ours: the bridge knows its callers by it.
    std::unique_ptr<BridgeClient> m_interruptions;
};

// The endpoints, or the override file PLASMA_AMBIENT_ENDPOINTS names. A file that cannot be read
// or is not valid leaves the defaults.
Endpoints endpointsFromEnvironment();

// The whole process: command line, application object, signals, event loop.
int run(int argc, char **argv);

} // namespace ambient
