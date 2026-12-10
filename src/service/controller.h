// The heart of the service: runs the commands of the contract, holds the settings and decides,
// from what the observers report, whether a session runs.
#pragma once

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
    Session session() const { return m_session; }
    const Settings &settings() const { return m_settings; }
    const PolicyInputs &inputs() const { return m_inputs; }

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
    void sessionChanged(ambient::Session session);
    void settingsChanged();
    void nextRequested();

private:
    QByteArray run(const Request &request);
    QByteArray runConfigure(const Request &request);
    void evaluate();
    void setSession(Session session);
    void publish();

    SettingsStore &m_store;
    QString m_version;
    QList<Collection> m_collections;
    QStringList m_collectionIds;
    Settings m_settings;
    PolicyInputs m_inputs;
    Session m_session = Session::None;
    Blocker m_blocker = Blocker::None;
    std::optional<MediaItem> m_current;
    bool m_immichConfigured = false;
    bool m_immichConnected = false;
    PictureCounts m_pictures;
    FootageStatus m_footage;
    ReplyCache m_replies;
    QJsonObject m_published;
    QString m_publishedState;
};

} // namespace ambient
