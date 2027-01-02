// Who has the whole display: org.bigscreen.ExclusiveDisplay. A player outside the desktop (Dolby
// Vision) can take it; the desktop then has no screen, and nothing Ambient draws can be seen. The
// service gives the display back to whoever asks. No call here ever starts it: an absent service
// means the display is free.
#pragma once

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QString>

#include <functional>

class QDBusMessage;

namespace ambient {

// The service answers a Yield within 5 s.
inline constexpr int kYieldTimeoutMs = 7000;

class DisplayClient : public QObject {
    Q_OBJECT
public:
    explicit DisplayClient(QDBusConnection bus, QObject *parent = nullptr);
    // A player has the display, or it is on its way there or back.
    bool taken() const { return m_taken; }

    // Asks for the desktop for a requested session: the film pauses, and stays paused also when
    // the session ends. `done` hears whether the display is back, unless release() came first.
    void ask(std::function<void(bool back)> done);
    // The session is over, or not wanted any more. Nothing when nothing was asked.
    void release();

Q_SIGNALS:
    void takenChanged(bool taken);

private Q_SLOTS:
    void onPropertiesChanged(const QDBusMessage &message);

private:
    void read();
    void setTaken(bool taken);
    void end(const QString &yield);

    QDBusConnection m_bus;
    QDBusServiceWatcher m_watcher;
    bool m_taken = false;
    quint64 m_asked = 0; // the number of the last ask; an answer to an earlier one is not wanted
    QString m_yield; // what the service holds for the session
};

} // namespace ambient
