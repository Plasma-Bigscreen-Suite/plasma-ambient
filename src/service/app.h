// The service process: wires the parts together and runs until SIGTERM or SIGINT.
#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QString>

#include <memory>

namespace ambient {

class AmbientWindow;
class Controller;
class DBusEndpoint;
class SettingsStore;
class SystemClock;
class ViewBridge;

inline constexpr int kExitOk = 0;
inline constexpr int kExitFailure = 1;
inline constexpr int kExitUsage = 2;
inline constexpr int kExitAlreadyRunning = 3;

class App : public QObject {
    Q_OBJECT
public:
    App(const QString &configDirectory, QDBusConnection bus, QObject *parent = nullptr);
    ~App() override;

    // Brings the service up. Returns kExitOk, or the exit code when it cannot run.
    int start();

    Controller &controller() const { return *m_controller; }
    DBusEndpoint &endpoint() const { return *m_endpoint; }
    ViewBridge &bridge() const { return *m_bridge; }
    AmbientWindow &window() const { return *m_window; }

private:
    std::unique_ptr<SettingsStore> m_store;
    std::unique_ptr<Controller> m_controller;
    std::unique_ptr<DBusEndpoint> m_endpoint;
    std::unique_ptr<SystemClock> m_clock;
    std::unique_ptr<ViewBridge> m_bridge;
    std::unique_ptr<AmbientWindow> m_window;
};

// The whole process: command line, application object, signals, event loop.
int run(int argc, char **argv);

} // namespace ambient
