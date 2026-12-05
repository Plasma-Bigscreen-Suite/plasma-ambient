#include "idleprobe.h"

#include <QGuiApplication>
#include <QTextStream>

#include <cstdio>
#include <cstring>

int main(int argc, char **argv)
{
    QTextStream out(stdout);
    if (argc == 2 && std::strcmp(argv[1], "--version") == 0) {
        out << "plasma-ambient-service " << AMBIENT_VERSION << '\n';
        return 0;
    }
    if (argc == 3 && std::strcmp(argv[1], "--probe-idle") == 0) {
        bool ok = false;
        const int seconds = QString::fromLocal8Bit(argv[2]).toInt(&ok);
        if (ok && seconds >= 1 && seconds <= 3600) {
            int qtArgc = 1;
            QGuiApplication app(qtArgc, argv);
            return ambient::runIdleProbe(seconds, out);
        }
    }
    QTextStream(stderr) << "usage: plasma-ambient-service [--version | --probe-idle <1..3600>]\n";
    return 2;
}
