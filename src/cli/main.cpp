#include "cli.h"
#include "updater.h"

#include <QCoreApplication>

namespace {

int update(QTextStream &out, QTextStream &err)
{
    return ambient::runUpdate(
        ambient::UpdaterConfig::fromEnvironment(), QDBusConnection::sessionBus(), out, err);
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    QTextStream err(stderr);
    return ambient::runCli(app.arguments().mid(1), QDBusConnection::sessionBus(), out, err, update);
}
