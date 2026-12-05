#include "app.h"

#include "ambientwindow.h"
#include "controller.h"
#include "dbusendpoint.h"
#include "idleprobe.h"
#include "settingsstore.h"
#include "viewbridge.h"

#include <QGuiApplication>
#include <QLoggingCategory>
#include <QSocketNotifier>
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

// SIGTERM and SIGINT quit the event loop, so the process exits through main and its coverage
// counters and files are written.
void quitOnSignals(QCoreApplication &app)
{
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, signalPipe) == 0) {
        auto *notifier = new QSocketNotifier(signalPipe[1], QSocketNotifier::Read, &app);
        QObject::connect(notifier, &QSocketNotifier::activated, &app, [] {
            char byte = 0;
            [[maybe_unused]] const auto read = ::read(signalPipe[1], &byte, 1);
            qCInfo(lcService) << "stopping on a signal";
            QCoreApplication::quit();
        });
        struct sigaction action = { };
        action.sa_handler = onSignal;
        sigemptyset(&action.sa_mask);
        action.sa_flags = SA_RESTART;
        sigaction(SIGTERM, &action, nullptr);
        sigaction(SIGINT, &action, nullptr);
    }
}

int usage()
{
    QTextStream(stderr) << "usage: plasma-ambient-service [--version | --self-check | "
                           "--probe-idle <1..3600>]\n";
    return kExitUsage;
}

} // namespace

App::App(const QString &configDirectory, QDBusConnection bus, QObject *parent)
    : QObject(parent), m_store(std::make_unique<SettingsStore>(configDirectory)),
      m_controller(std::make_unique<Controller>(*m_store, QStringLiteral(AMBIENT_VERSION))),
      m_endpoint(std::make_unique<DBusEndpoint>(*m_controller, bus)),
      m_clock(std::make_unique<SystemClock>()),
      m_bridge(std::make_unique<ViewBridge>(*m_clock, systemRandom)),
      m_window(std::make_unique<AmbientWindow>(*m_controller, *m_bridge))
{
    m_bridge->setSettings(m_controller->settings());
    connect(m_controller.get(), &Controller::settingsChanged, m_bridge.get(),
        [this] { m_bridge->setSettings(m_controller->settings()); });
}

App::~App() = default;

int App::start()
{
    if (!m_endpoint->publish()) {
        QTextStream(stderr) << "plasma-ambient-service: " << kServiceName
                            << " is already owned on the session bus\n";
        return kExitAlreadyRunning;
    }
    qCInfo(lcService) << "running, version" << AMBIENT_VERSION;
    return kExitOk;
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
    if (argc == 3 && first == QLatin1String("--probe-idle")) {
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
    if (first == QLatin1String("--self-check")) {
        const QString problem = AmbientWindow::checkView();
        out << "plasma-ambient-service " << AMBIENT_VERSION << ", Qt " << qVersion() << ", view "
            << (problem.isEmpty() ? QStringLiteral("loads") : problem) << '\n';
        return problem.isEmpty() ? kExitOk : kExitFailure;
    }
    app.setQuitOnLastWindowClosed(false);
    quitOnSignals(app);
    App service(SettingsStore::defaultDirectory(), QDBusConnection::sessionBus());
    const int code = service.start();
    if (code != kExitOk)
        return code;
    return app.exec();
}

} // namespace ambient
