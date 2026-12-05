// `--probe-idle <seconds>`: a non-visual check of the idle protocol on a real session. It maps
// no window and owns no bus name: it watches idle both ways, prints what happens and exits.
#pragma once

#include "ports.h"

#include <QTextStream>

namespace ambient {

// The probe itself, on any pair of idle sources (the real ones, or fakes in the tests).
// `version` is the protocol version the sources are bound to.
int probeIdle(
    int seconds, QTextStream &out, IdleSource &honour, IdleSource &inputOnly, int version);

// Needs a QGuiApplication. Returns the process exit code: 0 after three timeouts, 1 when the
// session is not Wayland or the compositor does not offer the protocol.
int runIdleProbe(int seconds, QTextStream &out);

} // namespace ambient
