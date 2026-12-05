#include "idleprobe.h"

#include "dbusinhibitions.h"
#include "settings.h"
#include "waylandidlenotifier.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QTimer>

namespace ambient {

namespace {

void printInhibitions(QTextStream &out)
{
    const QStringList ignored = Settings().ignoredInhibitors();
    bool present = false;
    const QList<Inhibition> entries
        = readActiveInhibitions(QDBusConnection::sessionBus(), &present);
    if (!present)
        out << "inhibitions: PolicyAgent not on the session bus\n";
    for (const Inhibition &entry : entries) {
        out << "inhibition: what=" << entry.what << " application=" << entry.application
            << " mode=" << entry.mode << " flags=" << entry.flags << " reason=\"" << entry.reason
            << '"' << (ignored.contains(entry.application) ? " (ignored)" : "") << '\n';
    }
    out << "inhibitions: blocking=" << (inhibitionsBlock(entries, ignored) ? "true" : "false")
        << '\n';
    out.flush();
}

} // namespace

int runIdleProbe(int seconds, QTextStream &out)
{
    if (QGuiApplication::platformName() != QLatin1String("wayland")) {
        out << "probe-idle: needs a Wayland session, platform is "
            << QGuiApplication::platformName() << '\n';
        return 1;
    }
    WaylandIdleNotifier honour;
    WaylandIdleNotifier inputOnly;
    QEventLoop loop;
    QTimer bindWait;
    bindWait.setSingleShot(true);
    QObject::connect(&bindWait, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&inputOnly, &IdleSource::availableChanged, &loop, &QEventLoop::quit);
    if (!(honour.available() && inputOnly.available())) {
        bindWait.start(2000);
        loop.exec();
    }
    if (!(honour.available() && inputOnly.available())) {
        out << "probe-idle: the compositor offers no ext_idle_notifier_v1\n";
        return 1;
    }
    out << "ext_idle_notifier_v1: version " << inputOnly.boundVersion() << '\n';
    if (inputOnly.boundVersion() < 2)
        out << "input_only: version 1, falls back to honouring inhibitors\n";
    printInhibitions(out);

    QElapsedTimer clock;
    clock.start();
    auto report = [&out, &clock](const char *name) {
        return [&out, &clock, name](bool idle) {
            out << name << ": " << (idle ? "idled" : "resumed") << " at +"
                << QString::number(clock.elapsed() / 1000.0, 'f', 1) << "s\n";
            out.flush();
        };
    };
    QObject::connect(&honour, &IdleSource::idleChanged, report("honour_inhibitors"));
    QObject::connect(&inputOnly, &IdleSource::idleChanged, report("input_only"));
    honour.watch(std::chrono::seconds(seconds), IdleMode::HonourInhibitors);
    inputOnly.watch(std::chrono::seconds(seconds), IdleMode::InputOnly);
    out << "watching: timeout " << seconds << "s, exiting at +" << 3 * seconds << "s\n";
    out.flush();

    QTimer::singleShot(std::chrono::seconds(3 * seconds), &loop, &QEventLoop::quit);
    loop.exec();
    printInhibitions(out);
    out << "probe-idle: done\n";
    return 0;
}

} // namespace ambient
