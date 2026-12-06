// plasma-ambient: the command line client and the plasma-ambient:// link handler. Thin: it
// validates, sends one Execute request (or OpenSettings) and prints the reply.
#pragma once

#include <QDBusConnection>
#include <QStringList>
#include <QTextStream>

#include <functional>

namespace ambient {

inline constexpr int kCliOk = 0;
inline constexpr int kCliErrorReply = 1; // the service answered with an error
inline constexpr int kCliUsage = 2;
inline constexpr int kCliUnreachable = 3; // the service is not running or did not answer

// Runs `plasma-ambient update`; returns the exit code.
using UpdateCommand = std::function<int(QTextStream &out, QTextStream &err)>;

// `arguments` excludes the program name.
int runCli(const QStringList &arguments, QDBusConnection bus, QTextStream &out, QTextStream &err,
    const UpdateCommand &update);

} // namespace ambient
