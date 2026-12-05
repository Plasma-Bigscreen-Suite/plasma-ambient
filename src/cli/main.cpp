#include "cli.h"

#include <QCoreApplication>

namespace {

int noUpdate(QTextStream &, QTextStream &error)
{
    error << "plasma-ambient: this build cannot update itself\n";
    return ambient::kCliErrorReply;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    QTextStream err(stderr);
    return ambient::runCli(
        app.arguments().mid(1), QDBusConnection::sessionBus(), out, err, noUpdate);
}
