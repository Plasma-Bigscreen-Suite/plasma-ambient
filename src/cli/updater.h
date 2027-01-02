// plasma-ambient update: finds the latest release, stages it beside the running one with the
// installed get.sh, switches only while Ambient is idle, checks that the new service answers and
// goes back to the previous release when it does not. The file work is in the shell scripts, which
// also know what runs the service (systemd or the suite); the decisions are here.
#pragma once

#include "suiteservice.h"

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
    QString suite = suiteCommand(); // asked how the service is, where systemd does not run it
    int requestTimeoutMs = 20000;
    int healthTimeoutMs = 30000;
    int healthPollMs = 1000;
    int suiteTimeoutMs = 60000;
    // A source build takes minutes, but this one uses few processors and only what is left of them.
    int scriptTimeoutMs = 2 * 60 * 60 * 1000;

    // The installed layout: PLASMA_AMBIENT_RELEASES or GitHub, ~/.local/share/plasma-ambient.
    static UpdaterConfig fromEnvironment();
};

// Returns the exit code: 0 when up to date, updated, or waiting for Ambient to become idle;
// 1 when the latest release cannot be found, staged, or started (then the previous release is
// active again and the version is not tried again). A release whose build failed here is left alone
// by the nightly runs, which is no failure of theirs; a person who runs this has it built again.
int runUpdate(const UpdaterConfig &config, QDBusConnection bus, QTextStream &out, QTextStream &err);

} // namespace ambient
