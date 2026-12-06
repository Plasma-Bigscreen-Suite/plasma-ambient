// Whether a name is owned on the bus, for the settings window's status (the bridge, which Ambient
// otherwise never needs).
#pragma once

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QObject>

namespace ambient {

inline constexpr auto kBridgeService = "org.bigscreen.Bridge";

class NameWatcher : public QObject {
    Q_OBJECT
public:
    NameWatcher(const QString &service, QDBusConnection bus, QObject *parent = nullptr);
    bool present() const { return m_present; }

Q_SIGNALS:
    void presentChanged(bool present);

private:
    void setPresent(bool present);

    QDBusServiceWatcher m_watcher;
    bool m_present = false;
};

} // namespace ambient
