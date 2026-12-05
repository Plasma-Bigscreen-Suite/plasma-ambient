// `--probe-idle <seconds>`: a non-visual check of the idle protocol on a real session. It maps
// no window and owns no bus name: it watches idle both ways, prints what happens and exits.
#pragma once

#include <QTextStream>

namespace ambient {

// Needs a QGuiApplication. Returns the process exit code: 0 after three timeouts, 1 when the
// session is not Wayland or the compositor does not offer the protocol.
int runIdleProbe(int seconds, QTextStream &out);

} // namespace ambient
