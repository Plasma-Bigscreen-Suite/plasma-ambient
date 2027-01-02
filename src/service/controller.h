// The heart of the service: runs the commands of the contract, holds the settings and decides,
// from what the observers report, whether a session runs.
#pragma once

#include "bridgeclient.h"
#include "media.h"
#include "policy.h"
#include "protocol.h"
#include "resolution.h"
#include "scenic.h"
#include "settings.h"
#include "viewmodel.h"

#include <QJsonObject>
#include <QObject>

#include <functional>
#include <optional>

namespace ambient {

class DisplayClient;
class SettingsStore;

class Controller : public QObject {
    Q_OBJECT
public:
    Controller(SettingsStore &store, const QString &version, QObject *parent = nullptr);

    // Runs one Execute request and returns the reply text. Never blocks.
    QByteArray execute(const QByteArray &request);

    QString version() const;
    QString state() const; // "idle" or "active"
    QJsonObject getState() const;
    // The session that was decided, and the one that shows: a requested session shows only once
    // the bridge has answered.
    Session session() const { return m_session; }
    Session shown() const { return m_shown; }
    const Settings &settings() const { return m_settings; }
    const PolicyInputs &inputs() const { return m_inputs; }

    // Requested sessions take the television's sound through this from now on (contracts,
    // section 5). It must outlive every event this object handles.
    void useBridge(BridgeClient &bridge);
    // Requested sessions ask for the display through this when a film has all of it. It must
    // outlive every event this object handles.
    void useDisplay(DisplayClient &display) { m_display = &display; }
    // Ends the session, starts none any more, and calls `done` when the bridge has confirmed the
    // end of what it held or did not in time. A second call does not wait.
    void shutdown(std::function<void()> done);
    bool stopping() const { return m_stopping; }

    // The observers report through this; the session is decided again afterwards.
    void updateInputs(const std::function<void(PolicyInputs &)> &change);
    // A key, button or touch on the Ambient window. An idle start needs a fresh idle report.
    void endByInput();
    // What the slideshow shows; nullopt while the fallback shows.
    void setCurrent(const std::optional<MediaItem> &item);
    void setImmichStatus(bool configured, bool connected);
    // How many cached pictures there are and how many are good enough for min_resolution.
    void setPictureCounts(const PictureCounts &counts);
    const PictureCounts &pictureCounts() const { return m_pictures; }
    // What motion scenery can show (get_state `footage`).
    void setFootage(const FootageStatus &footage);
    const FootageStatus &footage() const { return m_footage; }
    // Applies settings changed outside `configure` (the settings window), saved like `configure`.
    bool applySettings(const Settings &settings);

Q_SIGNALS:
    void stateChanged();
    void statePropertyChanged(const QString &state);
    // What shows changed: map or unmap.
    void sessionChanged(ambient::Session session);
    // What was decided changed, after what shows: a requested session that ends before the bridge
    // has answered never shows.
    void sessionDecided(ambient::Session session);
    void settingsChanged();
    void nextRequested();

private:
    QByteArray run(const Request &request);
    QByteArray runConfigure(const Request &request);
    void evaluate();
    void setSession(Session session);
    // The film gave the display back for the requested session, or did not. Not called for a
    // session that ended meanwhile: that released the display.
    void displayBack(bool back);
    // Has what plays pause, then shows the requested session.
    void takeSound();
    // The bridge answered the take with this number, or did not in time; then it may again, late.
    void taken(quint64 take, const std::optional<Hold> &hold);
    void endHold(const Hold &hold);
    void show();
    void publish();

    SettingsStore &m_store;
    QString m_version;
    QList<Collection> m_collections;
    QStringList m_collectionIds;
    Settings m_settings;
    PolicyInputs m_inputs;
    Session m_session = Session::None;
    Session m_shown = Session::None;
    Blocker m_blocker = Blocker::None;
    std::optional<MediaItem> m_current;
    bool m_immichConfigured = false;
    bool m_immichConnected = false;
    PictureCounts m_pictures;
    FootageStatus m_footage;
    ReplyCache m_replies;
    BridgeClient *m_bridge = nullptr;
    DisplayClient *m_display = nullptr;
    // The interruption the bridge holds while a requested session shows.
    std::optional<Hold> m_hold;
    quint64 m_take = 0; // the number of the last take; an answer to an earlier one is not wanted
    int m_ending = 0; // End calls not answered yet
    bool m_stopping = false;
    std::function<void()> m_stopped; // waits for them
    QJsonObject m_published;
    QString m_publishedState;
};

} // namespace ambient
