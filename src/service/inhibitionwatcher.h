// PolicyAgent's ActiveInhibitions, followed through PropertiesChanged. An absent service means
// nothing is inhibited.
#pragma once

#include "policy.h"

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QStringList>

class QDBusMessage;

namespace ambient {

class InhibitionWatcher : public QObject {
    Q_OBJECT
public:
    explicit InhibitionWatcher(QDBusConnection bus, QObject *parent = nullptr);

    void setIgnored(const QStringList &applications);
    bool inhibited() const { return m_inhibited; }
    QList<Inhibition> entries() const { return m_entries; }

Q_SIGNALS:
    void inhibitedChanged(bool inhibited);

private Q_SLOTS:
    void onPropertiesChanged(const QDBusMessage &message);

private:
    void read();
    void setEntries(const QList<Inhibition> &entries);

    QDBusConnection m_bus;
    QDBusServiceWatcher m_watcher;
    QStringList m_ignored;
    QList<Inhibition> m_entries;
    bool m_inhibited = false;
};

} // namespace ambient
