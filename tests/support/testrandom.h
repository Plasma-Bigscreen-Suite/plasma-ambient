// Deterministic randomness for tests.
#pragma once

#include "random.h"

#include <QList>

#include <memory>

namespace ambient::test {

// A fixed linear congruential sequence: the same seed gives the same draws.
inline Random seeded(quint32 seed)
{
    auto state = std::make_shared<quint64>(seed);
    return [state](quint32 bound) {
        *state = (*state * 6364136223846793005ULL + 1442695040888963407ULL);
        return static_cast<quint32>((*state >> 33) % bound);
    };
}

// Always returns the given fraction of the bound (0 = lowest, 1 = highest).
inline Random fixed(double fraction)
{
    return [fraction](quint32 bound) {
        const auto value = static_cast<quint32>(fraction * bound);
        return value >= bound ? bound - 1 : value;
    };
}

// Returns the listed values in turn (each taken modulo the bound), then repeats.
inline Random sequence(QList<quint32> values)
{
    auto index = std::make_shared<qsizetype>(0);
    return [values, index](quint32 bound) {
        const quint32 value = values[*index % values.size()];
        ++*index;
        return value % bound;
    };
}

} // namespace ambient::test
