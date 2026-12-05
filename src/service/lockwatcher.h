// The session lock: org.freedesktop.ScreenSaver GetActive and ActiveChanged. An absent service
// means unlocked.
#pragma once

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QObject>

namespace ambient {

class LockWatcher : public QObject {
    Q_OBJECT
public:
    explicit LockWatcher(QDBusConnection bus, QObject *parent = nullptr);
    bool locked() const { return m_locked; }

Q_SIGNALS:
    void lockedChanged(bool locked);

private Q_SLOTS:
    void onActiveChanged(bool active);

private:
    void read();
    void setLocked(bool locked);

    QDBusConnection m_bus;
    QDBusServiceWatcher m_watcher;
    bool m_locked = false;
};

} // namespace ambient
