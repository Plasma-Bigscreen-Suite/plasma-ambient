#include "ports.h"

#include <QElapsedTimer>
#include <QRandomGenerator>

namespace ambient {

qint64 SystemClock::monotonicMs() const
{
    QElapsedTimer timer;
    timer.start();
    return timer.msecsSinceReference();
}

QDateTime SystemClock::now() const
{
    return QDateTime::currentDateTime();
}

quint32 systemRandom(quint32 bound)
{
    return QRandomGenerator::global()->bounded(bound);
}

} // namespace ambient
