// org.bigscreen.Ambient and org.bigscreen.Ambient.Local on /org/bigscreen/Ambient.
#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusContext>
#include <QObject>

namespace ambient {

class Controller;

inline constexpr auto kServiceName = "org.bigscreen.Ambient";
inline constexpr auto kObjectPath = "/org/bigscreen/Ambient";

// A QDBusContext: Qt hands a call's context to the exported object, not to its adaptors.
class DBusEndpoint : public QObject, public QDBusContext {
    Q_OBJECT
public:
    DBusEndpoint(Controller &controller, QDBusConnection bus, QObject *parent = nullptr);
    ~DBusEndpoint() override;

    // Registers the object, then the name. false when another process owns the name: owning it
    // is the single-instance lock.
    bool publish();

Q_SIGNALS:
    void openSettingsRequested();

private:
    QDBusConnection m_bus;
    bool m_registered = false;
};

// The two interfaces, as adaptors of the endpoint object.
class AmbientAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bigscreen.Ambient")
    Q_PROPERTY(uint Protocol READ protocol)
    Q_PROPERTY(QString Version READ version)
    Q_PROPERTY(QString State READ state)
public:
    AmbientAdaptor(DBusEndpoint *endpoint, Controller &controller, const QDBusConnection &bus);
    uint protocol() const;
    QString version() const;
    QString state() const;

public Q_SLOTS:
    QString Execute(const QString &request);

Q_SIGNALS:
    void StateChanged();

private:
    void announceState(const QString &state);

    Controller &m_controller;
    QDBusConnection m_bus;
};

class LocalAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bigscreen.Ambient.Local")
    // Who started what is on screen: "idle" (Ambient itself, the television was idle), "request"
    // (the remote, a voice command, Home Assistant, the command line) or "none". The updater
    // switches releases under the first, never under the second.
    Q_PROPERTY(QString StartedBy READ startedBy)
public:
    LocalAdaptor(DBusEndpoint *endpoint, Controller &controller);
    QString startedBy() const;

public Q_SLOTS:
    // Fails with org.bigscreen.Ambient.Error.Locked while the session is locked.
    void OpenSettings();

private:
    DBusEndpoint *m_endpoint;
    Controller &m_controller;
};

} // namespace ambient
