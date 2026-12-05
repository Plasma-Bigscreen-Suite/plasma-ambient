// An IdleSource the test drives by hand.
#pragma once

#include "ports.h"

namespace test {

class FakeIdleSource : public ambient::IdleSource {
public:
    bool isAvailable = true;
    bool isIdle = false;
    std::chrono::milliseconds timeout { 0 };
    ambient::IdleMode mode = ambient::IdleMode::HonourInhibitors;
    int watches = 0;

    bool available() const override { return isAvailable; }
    void watch(std::chrono::milliseconds newTimeout, ambient::IdleMode newMode) override
    {
        timeout = newTimeout;
        mode = newMode;
        ++watches;
        setIdle(false);
    }
    bool idle() const override { return isIdle; }

    void setIdle(bool idle)
    {
        if (isIdle == idle)
            return;
        isIdle = idle;
        Q_EMIT idleChanged(idle);
    }
    void setAvailable(bool available)
    {
        isAvailable = available;
        Q_EMIT availableChanged(available);
    }
};

} // namespace test
