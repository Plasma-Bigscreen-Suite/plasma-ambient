// The full-screen Ambient window: it exists only while a session runs. Any key, button, wheel
// turn or touch on it ends the session and goes no further.
#pragma once

#include "policy.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

class QQuickView;
class QWindow;

namespace ambient {

class Controller;
class ViewBridge;

class AmbientWindow : public QObject {
    Q_OBJECT
public:
    AmbientWindow(Controller &controller, ViewBridge &bridge, QObject *parent = nullptr);
    ~AmbientWindow() override;

    QWindow *window() const;
    bool exposed() const { return m_exposed; }

    // Loads the view once without showing it: the --self-check of a release. Empty on success,
    // else what failed.
    static QString checkView();

    // Replaces the QML import paths of the next view (Ambient's own module stays reachable). Tests
    // use it to load the view where Qt Multimedia cannot be found.
    void setImportPaths(const QStringList &paths) { m_importPaths = paths; }

    // Installed on the view: ends the session on input and follows exposure and size.
    bool eventFilter(QObject *watched, QEvent *event) override;

Q_SIGNALS:
    // The window was created or became visible on screen (true), or went away or stopped being
    // shown, as when the display is off (false).
    void exposedChanged(bool exposed);

private:
    void onSession(Session session);
    void create();
    void destroy();
    void setExposed(bool exposed);

    Controller &m_controller;
    ViewBridge &m_bridge;
    QQuickView *m_view = nullptr;
    QStringList m_importPaths;
    bool m_exposed = false;
};

} // namespace ambient
