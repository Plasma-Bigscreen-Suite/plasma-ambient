// The seams between the service and the world, so components can be tested against fakes.
#pragma once

#include <QDateTime>
#include <QObject>

#include <chrono>

namespace ambient {

enum class IdleMode { HonourInhibitors, InputOnly };

// Reports whether the user has been idle for the watched timeout.
class IdleSource : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    // false when there is no Wayland connection or the compositor lacks the protocol.
    virtual bool available() const = 0;
    // Replaces the current watch. Idle starts false.
    virtual void watch(std::chrono::milliseconds timeout, IdleMode mode) = 0;
    virtual bool idle() const = 0;

Q_SIGNALS:
    void idleChanged(bool idle);
    void availableChanged(bool available);
};

class Clock {
public:
    virtual ~Clock() = default;
    virtual qint64 monotonicMs() const = 0;
    virtual QDateTime now() const = 0;
};

class SystemClock : public Clock {
public:
    qint64 monotonicMs() const override;
    QDateTime now() const override;
};

// Draws from the system's random generator.
quint32 systemRandom(quint32 bound);

} // namespace ambient
