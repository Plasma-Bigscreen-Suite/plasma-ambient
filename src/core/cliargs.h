// The command line and the plasma-ambient:// links: both turn into one Execute request, so a link
// can never do more than the D-Bus call.
#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace ambient {

struct Invocation {
    enum class Action { Execute, Settings, Update, Version, Help, Invalid };
    Action action = Action::Invalid;
    QJsonObject request; // for Execute: the command and its arguments, without the id
    QString error; // for Invalid: what is wrong
};

// arguments excludes the program name.
Invocation parseCommandLine(const QStringList &arguments);

// A link such as plasma-ambient://start?reason=remote or plasma-ambient://configure?interval=60.
// Only start, stop, next and configure are accepted.
Invocation parseLink(const QString &link);

QString usage();

} // namespace ambient
