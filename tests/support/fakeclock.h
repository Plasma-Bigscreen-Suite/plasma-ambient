// A clock the test sets by hand.
#pragma once

#include "ports.h"

namespace test {

class FakeClock : public ambient::Clock {
public:
    qint64 monotonic = 1000000;
    QDateTime wall { QDate(2026, 12, 5), QTime(7, 4, 30) };

    qint64 monotonicMs() const override { return monotonic; }
    QDateTime now() const override { return wall; }
    void advance(qint64 ms)
    {
        monotonic += ms;
        wall = wall.addMSecs(ms);
    }
};

} // namespace test
