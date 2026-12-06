// Reading PolicyAgent's ActiveInhibitions, a(ssssu), off the bus.
#pragma once

#include "policy.h"

#include <QDBusConnection>
#include <QVariant>

namespace ambient {

inline constexpr auto policyAgentService = "org.kde.Solid.PowerManagement.PolicyAgent";
inline constexpr auto policyAgentPath = "/org/kde/Solid/PowerManagement/PolicyAgent";
inline constexpr auto policyAgentInterface = "org.kde.Solid.PowerManagement.PolicyAgent";

// The entries in a demarshalled ActiveInhibitions value. Anything else gives an empty list.
QList<Inhibition> inhibitionsFromDBus(const QVariant &value);

// One blocking read of the property. Absent service or error: empty list, *present false.
QList<Inhibition> readActiveInhibitions(const QDBusConnection &bus, bool *present);

} // namespace ambient
