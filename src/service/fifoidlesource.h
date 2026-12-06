// Test hook (AMBIENT_TEST_HOOKS only, never in a release): an IdleSource that reads "idle" and
// "active" lines from the FIFO PLASMA_AMBIENT_IDLE_FIFO names, so the end-to-end tests can drive
// idleness in a service that runs as a separate process without a compositor.
#pragma once

#include "ports.h"

#include <QByteArray>
#include <QString>

class QSocketNotifier;

namespace ambient {

class FifoIdleSource : public IdleSource {
    Q_OBJECT
public:
    explicit FifoIdleSource(const QString &path, QObject *parent = nullptr);
    ~FifoIdleSource() override;

    bool available() const override;
    // The test decides when the user is idle; the timeout and the mode do not matter.
    void watch(std::chrono::milliseconds timeout, IdleMode mode) override;
    bool idle() const override;

private:
    void readLines();

    int m_fd = -1;
    QSocketNotifier *m_notifier = nullptr;
    QByteArray m_pending;
    bool m_idle = false;
};

} // namespace ambient
