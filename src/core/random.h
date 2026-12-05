// The randomness every decision takes, injected so tests are deterministic.
#pragma once

#include <QtGlobal>

#include <functional>

namespace ambient {

// Returns a uniformly distributed value in [0, bound). bound is at least 1.
using Random = std::function<quint32(quint32 bound)>;

// A uniformly distributed value in [low, high].
double uniform(const Random &random, double low, double high);

} // namespace ambient
