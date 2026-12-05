// The model behind the settings window: one list of rows the remote walks with Up and Down,
// changes with Left and Right and opens with Enter. Every change goes through the same
// validation as `configure` and is saved by the controller. The Immich key is write-only: no
// property, row or signal ever carries it.
#pragma once

#include "settingsstore.h"

#include <QObject>
#include <QVariantList>

#include <functional>

namespace ambient {

class Controller;
class ImmichClient;
enum class ImmichResult;

class SettingsController : public QObject {
    Q_OBJECT
    // Each row: {"key", "label", "value" (display text), "kind"}. Kinds: "toggle", "choice",
    // "number" (Left/Right change them), "text", "secret" (Enter edits), "picker" (Enter opens
    // a list), "action" (Enter runs it).
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)
    // The last result or problem, one line.
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // The key being edited as text ("immich_server", "immich_key") or "".
    Q_PROPERTY(QString editing READ editing NOTIFY editingChanged)
    // The text an edit starts from: the server address; never the key.
    Q_PROPERTY(QString editText READ editText NOTIFY editingChanged)
    // The open picker ("albums", "people") or "", and its items {"id", "name", "selected"}.
    Q_PROPERTY(QString picker READ picker NOTIFY pickerChanged)
    Q_PROPERTY(QVariantList pickerItems READ pickerItems NOTIFY pickerChanged)

public:
    using ApplySecrets = std::function<void(const Secrets &)>;

    SettingsController(Controller &controller, SettingsStore &store, ImmichClient &immich,
        ApplySecrets applySecrets, QObject *parent = nullptr);

    QVariantList rows() const;
    QString message() const { return m_message; }
    bool busy() const { return m_busy; }
    QString editing() const { return m_editing; }
    QString editText() const;
    QString picker() const { return m_picker; }
    QVariantList pickerItems() const;

    // Left (-1) or Right (+1) on a row.
    Q_INVOKABLE void step(int row, int delta);
    // Enter on a row.
    Q_INVOKABLE void activate(int row);
    // Ends the text edit. false (and a message) when the text is refused; the edit stays open.
    Q_INVOKABLE bool submitText(const QString &text);
    // Enter on a picker item.
    Q_INVOKABLE void togglePicked(int index);
    // Back: closes the edit or the picker (a picker saves its choice). At the top it asks for
    // the window to close.
    Q_INVOKABLE void back();

Q_SIGNALS:
    void rowsChanged();
    void messageChanged();
    void busyChanged();
    void editingChanged();
    void pickerChanged();
    void closeRequested();

private:
    struct PickerItem {
        QString id;
        QString name;
        bool selected = false;
    };

    QString keyAt(int row) const;
    bool apply(const QJsonObject &arguments);
    void setMessage(const QString &message);
    void setBusy(bool busy);
    void testConnection();
    void openPicker(const QString &key);
    bool saveSecrets(const Secrets &secrets);

    Controller &m_controller;
    SettingsStore &m_store;
    ImmichClient &m_immich;
    ApplySecrets m_applySecrets;
    Secrets m_secrets;
    QStringList m_collectionIds;
    QStringList m_collectionNames;
    QString m_message;
    bool m_busy = false;
    QString m_editing;
    QString m_picker;
    QList<PickerItem> m_items;
    QStringList m_unlisted; // chosen ids the server did not list; kept
};

// The text of an Immich result for the settings window; `permission` names what a 403 lacked.
QString connectionMessage(ImmichResult result, const QString &permission);

} // namespace ambient
