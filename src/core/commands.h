// The commands of org.bigscreen.Ambient (contracts.md, section 3), checked before anything runs.
#pragma once

#include "protocol.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace ambient {

// The command names this build accepts, in the order get_state lists them.
QStringList commandNames();

struct CommandCheck {
    bool ok = true;
    Error error = Error::InvalidRequest;
    QString message;
};

// Checks the command name and the arguments of every command except `configure`, whose
// arguments the settings model checks.
CommandCheck checkCommand(const Request &request);

// Redacts what must not reach a log from a URL: user info, query, fragment and the path.
QString redactUrl(const QString &url);

// Release versions: "1.2.3" or "v1.2.3". Only the three leading numbers count.
struct Version {
    int major = -1;
    int minor = -1;
    int patch = -1;
    bool valid() const;
};
Version parseVersion(const QString &text);
bool isNewer(const Version &candidate, const Version &installed);

} // namespace ambient
