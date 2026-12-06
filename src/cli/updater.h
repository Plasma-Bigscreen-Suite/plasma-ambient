// plasma-ambient update: finds the latest release, stages it beside the running one with the
// installed get.sh, switches only while Ambient is idle, checks that the new service answers and
// goes back to the previous release when it does not. The file work is in the shell scripts; the
// decisions are here.
#pragma once

#include <QDBusConnection>
#include <QProcessEnvironment>
#include <QString>
#include <QTextStream>
#include <QUrl>

namespace ambient {

struct UpdaterConfig {
    QUrl releases; // .../releases; the latest release redirects from .../releases/latest
    QString dataDir; // holds current, releases/ and update.json
    QString runningVersion; // the version this program was built as
    QProcessEnvironment environment; // for get.sh and install.sh
    QString shell = QStringLiteral("sh");
    int requestTimeoutMs = 20000;
    int healthTimeoutMs = 30000;
    int healthPollMs = 1000;
    int scriptTimeoutMs = 60 * 60 * 1000; // a source build takes minutes, not hours

    // The installed layout: PLASMA_AMBIENT_RELEASES or GitHub, ~/.local/share/plasma-ambient.
    static UpdaterConfig fromEnvironment();
};

// Returns the exit code: 0 when up to date, updated, or waiting for Ambient to become idle;
// 1 when the latest release cannot be found, staged, or started (then the previous release is
// active again and the version is not tried again).
int runUpdate(const UpdaterConfig &config, QDBusConnection bus, QTextStream &out, QTextStream &err);

} // namespace ambient
