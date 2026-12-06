// The settings window: one at a time, opened through org.bigscreen.Ambient.Local OpenSettings
// (the CLI's `settings`), never while the session is locked, closed by Back at its top level or
// by the lock.
#pragma once

#include "settingscontroller.h"

#include <QObject>

#include <memory>

class QQuickView;
class QWindow;

namespace ambient {

class SettingsWindow : public QObject {
    Q_OBJECT
public:
    SettingsWindow(Controller &controller, SettingsStore &store, ImmichClient &immich,
        SettingsController::ApplySecrets applySecrets, QObject *parent = nullptr);
    ~SettingsWindow() override;

    // Shows the window, or raises the open one. false while the session is locked.
    bool open();
    void close();

    QWindow *window() const;
    SettingsController *model() const { return m_model.get(); }

    // Loads the view once without showing it, for --self-check. Empty on success.
    static QString checkView();

Q_SIGNALS:
    void openChanged(bool open);

private:
    Controller &m_controller;
    SettingsStore &m_store;
    ImmichClient &m_immich;
    SettingsController::ApplySecrets m_applySecrets;
    std::unique_ptr<SettingsController> m_model;
    QQuickView *m_view = nullptr;
};

} // namespace ambient
