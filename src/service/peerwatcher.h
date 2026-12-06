// The State property of a peer component (Glance, Assist). An absent peer is "idle".
#pragma once

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QObject>

class QDBusMessage;

namespace ambient {

class PeerWatcher : public QObject {
    Q_OBJECT
public:
    // `service` is also the interface; the object path is derived from it
    // (org.bigscreen.Glance: /org/bigscreen/Glance).
    PeerWatcher(const QString &service, QDBusConnection bus, QObject *parent = nullptr);
    QString state() const { return m_state; }

Q_SIGNALS:
    void stateChanged(const QString &state);

private Q_SLOTS:
    void onPropertiesChanged(const QDBusMessage &message);

private:
    void read();
    void setState(const QString &state);

    QString m_service;
    QString m_path;
    QDBusConnection m_bus;
    QDBusServiceWatcher m_watcher;
    QString m_state = QStringLiteral("idle");
};

} // namespace ambient
