// Burn-in protection: the clock, the song line and the credits move slowly around their place,
// so no pixel shows the same thing for hours.
#pragma once

#include <QPointF>
#include <QtGlobal>

namespace ambient {

// The offset of persistent elements at a time, within ±amplitude pixels on each axis. It follows
// two slow sine waves with periods that do not divide each other (7 and 11 minutes), so the path
// covers the whole square over about an hour. Continuous: one call a minute and a short animated
// move between the results is enough.
QPointF driftOffset(qint64 epochSeconds, double amplitude);

} // namespace ambient
