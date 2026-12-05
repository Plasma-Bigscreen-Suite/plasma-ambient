// The service process: wires the parts together and runs until SIGTERM or SIGINT.
#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QString>

#include <memory>

namespace ambient {

class Controller;
class DBusEndpoint;
class SettingsStore;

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

private:
    std::unique_ptr<SettingsStore> m_store;
    std::unique_ptr<Controller> m_controller;
    std::unique_ptr<DBusEndpoint> m_endpoint;
};

// The whole process: command line, application object, signals, event loop.
int run(int argc, char **argv);

} // namespace ambient
