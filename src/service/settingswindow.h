// The settings window: one at a time, opened through org.bigscreen.Ambient.Local OpenSettings
// (the CLI's `settings`, the "Ambient Settings" launcher entry), never while the session is
// locked, closed by Back at its top level or by the lock. "Preview now" hides it while Ambient
// shows and brings it back when Ambient ends; closing the window stops a preview that has not
// appeared yet.
#pragma once

#include "settingscontroller.h"

#include <QObject>
#include <QQuickImageProvider>

#include <memory>

class QQuickView;
class QWindow;

namespace ambient {

inline constexpr auto kFallbackIcon = "dialog-information";

// `image://icon/<name>`: a freedesktop icon from the current theme. A name the theme does not have
// falls back to a generic icon, and without any icon theme to a drawn disc, so a missing icon
// never leaves a hole.
class IconImages : public QQuickImageProvider {
public:
    IconImages();
    QImage requestImage(const QString &id, QSize *size, const QSize &requested) override;
};

class SettingsWindow : public QObject {
    Q_OBJECT
public:
    SettingsWindow(Controller &controller, SettingsStore &store, ImmichClient &immich,
        Updates &updates, SettingsHooks hooks, QObject *parent = nullptr);
    ~SettingsWindow() override;

    // Shows the window, or raises the open one. false while the session is locked.
    bool open();
    void close();

    QWindow *window() const;
    SettingsController *model() const { return m_model.get(); }
    // Whether the window steps aside for a preview.
    bool previewing() const { return m_previewing; }

    // Whether the suite's bridge is on the bus, for the status rows.
    void setBridgePresent(bool present);

    // Saves what the window shows; false when it is closed or the file cannot be written.
    bool grab(const QString &file);
    // Opens the window at 1920x1080 and saves every section and one page of each kind into
    // `directory` (NN-name.png); returns the files. For --screenshot, offscreen.
    QStringList screenshots(const QString &directory);

    // Loads the view once without showing it, for --self-check. Empty on success.
    static QString checkView();

Q_SIGNALS:
    void openChanged(bool open);

private:
    void show();

    Controller &m_controller;
    SettingsStore &m_store;
    ImmichClient &m_immich;
    Updates &m_updates;
    SettingsHooks m_hooks;
    std::unique_ptr<SettingsController> m_model;
    QQuickView *m_view = nullptr;
    bool m_bridgePresent = false;
    bool m_previewing = false;
};

} // namespace ambient
