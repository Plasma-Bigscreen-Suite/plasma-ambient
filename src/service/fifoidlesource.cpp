#include "fifoidlesource.h"

#include <QFile>
#include <QLoggingCategory>
#include <QSocketNotifier>

#include <fcntl.h>
#include <unistd.h>

Q_LOGGING_CATEGORY(lcFifoIdle, "ambient.idle.fifo")

namespace ambient {

FifoIdleSource::FifoIdleSource(const QString &path, QObject *parent) : IdleSource(parent)
{
    // Read and write, so the FIFO never reports end of file between two writers.
    m_fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (m_fd < 0) {
        qCWarning(lcFifoIdle) << "PLASMA_AMBIENT_IDLE_FIFO cannot be opened";
        return;
    }
    qCWarning(lcFifoIdle) << "idleness comes from PLASMA_AMBIENT_IDLE_FIFO (a test build)";
    m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &FifoIdleSource::readLines);
}

FifoIdleSource::~FifoIdleSource()
{
    if (m_fd >= 0)
        ::close(m_fd);
}

bool FifoIdleSource::available() const
{
    return m_fd >= 0;
}

bool FifoIdleSource::idle() const
{
    return m_idle;
}

void FifoIdleSource::watch(std::chrono::milliseconds timeout, IdleMode mode)
{
    qCDebug(lcFifoIdle) << "watch for" << timeout.count() << "ms, mode" << int(mode) << "(ignored)";
}

void FifoIdleSource::readLines()
{
    char buffer[256];
    ssize_t count = 0;
    while ((count = ::read(m_fd, buffer, sizeof buffer)) > 0)
        m_pending.append(buffer, count);
    qsizetype end = 0;
    while ((end = m_pending.indexOf('\n')) >= 0) {
        const QByteArray line = m_pending.left(end).trimmed();
        m_pending.remove(0, end + 1);
        if (line != "idle" && line != "active")
            continue;
        const bool idle = line == "idle";
        if (idle == m_idle)
            continue;
        m_idle = idle;
        Q_EMIT idleChanged(idle);
    }
}

} // namespace ambient
