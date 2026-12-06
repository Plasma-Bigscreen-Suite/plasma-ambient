// The model behind the settings window, for a remote with Up, Down, Left, Right, OK and Back.
// The window shows a status card on top, the sections on the left and the rows of the open
// section on the right; a row's page (its values and "Reset to default", the Immich albums,
// people and tags, a confirmation) or a text entry replaces the rows. Every change goes through
// the same validation as `configure` and is saved by the controller, so it applies at once. The
// Immich key is write-only: no property, row or signal ever carries it.
#pragma once

#include "settingsstore.h"

#include <QObject>
#include <QVariantList>

#include <functional>

namespace ambient {

class Controller;
class ImmichClient;
struct NamedId;
enum class ImmichResult;

// What the settings window needs from the rest of the service.
struct SettingsHooks {
    // A new Immich server and key (or none) was saved. This and clearCache may be empty.
    std::function<void(const Secrets &)> applySecrets;
    // The bytes in the media cache, and emptying it.
    std::function<qint64()> cacheBytes;
    std::function<void()> clearCache;
};

class SettingsController : public QObject {
    Q_OBJECT
    // [{"label", "iconSource"}]; the open one.
    Q_PROPERTY(QVariantList sections READ sections CONSTANT)
    Q_PROPERTY(int section READ section NOTIFY sectionChanged)
    // The open section's rows: {"key", "label", "value" (display text), "kind", "help" (one
    // line, with the default), "adjustable" (Left and Right change it)}. Kinds: "action",
    // "toggle", "choice", "number", "text", "secret", "picker", "date", "names".
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)
    // The status card: [{"label", "value"}].
    Q_PROPERTY(QVariantList status READ status NOTIFY rowsChanged)
    // Where the keys go: "sections", "rows", "page" or "edit".
    Q_PROPERTY(QString area READ area NOTIFY areaChanged)
    // The heading: the window's name, or the row whose page or edit is open.
    Q_PROPERTY(QString title READ title NOTIFY areaChanged)
    // What the keys do now: [{"key", "action"}] for the hint bar.
    Q_PROPERTY(QVariantList hints READ hints NOTIFY hintsChanged)
    // The last result or problem, one line.
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // The key being edited as text or "", and how: the text it starts from (never the key), the
    // input method hints, whether it is a secret (password echo) and the placeholder.
    Q_PROPERTY(QString editing READ editing NOTIFY areaChanged)
    Q_PROPERTY(QString editText READ editText NOTIFY areaChanged)
    Q_PROPERTY(int editHints READ editHints NOTIFY areaChanged)
    Q_PROPERTY(bool editSecret READ editSecret NOTIFY areaChanged)
    Q_PROPERTY(QString editPlaceholder READ editPlaceholder NOTIFY areaChanged)
    // The open page (a setting's key, or "confirm") or "", its items {"id", "name",
    // "selected"}, whether several can be marked, the item the cursor starts on and what the
    // page is about.
    Q_PROPERTY(QString picker READ picker NOTIFY pickerChanged)
    Q_PROPERTY(QVariantList pickerItems READ pickerItems NOTIFY pickerChanged)
    Q_PROPERTY(bool pickerMulti READ pickerMulti NOTIFY pickerChanged)
    Q_PROPERTY(int pickerIndex READ pickerIndex NOTIFY pickerChanged)
    Q_PROPERTY(QString pageHelp READ pageHelp NOTIFY areaChanged)
    // The overscan setting as a fraction of the screen, and how long focus moves take (0 with
    // reduced or no motion).
    Q_PROPERTY(double safeArea READ safeArea NOTIFY rowsChanged)
    Q_PROPERTY(int moveDuration READ moveDuration NOTIFY rowsChanged)

public:
    SettingsController(Controller &controller, SettingsStore &store, ImmichClient &immich,
        SettingsHooks hooks, QObject *parent = nullptr);

    QVariantList sections() const;
    int section() const { return m_section; }
    QVariantList rows() const;
    QVariantList status() const;
    QString area() const;
    QString title() const;
    QVariantList hints() const;
    QString message() const { return m_message; }
    bool busy() const { return m_busy; }
    QString editing() const;
    QString editText() const;
    int editHints() const;
    bool editSecret() const { return m_editing == QLatin1String("immich_key"); }
    QString editPlaceholder() const;
    QString picker() const { return m_picker; }
    QVariantList pickerItems() const;
    bool pickerMulti() const { return m_multi; }
    int pickerIndex() const;
    QString pageHelp() const;
    double safeArea() const;
    int moveDuration() const;

    // Whether the suite's bridge is on the bus.
    void setBridgePresent(bool present);
    // Opens the section that holds `key` and returns the key's row in it, or -1.
    int locate(const QString &key);

    // The cursor of the sections column moved.
    Q_INVOKABLE void selectSection(int section);
    // The cursor of the rows moved (for the hints).
    Q_INVOKABLE void setRow(int row);
    // Right or OK on a section.
    Q_INVOKABLE void enterRows();
    // Left (-1) or Right (+1) on a row; a held key moves numbers faster.
    Q_INVOKABLE void step(int row, int delta, bool autoRepeat = false);
    // OK on a row.
    Q_INVOKABLE void activate(int row);
    // Ends the text edit. false (and a message) when the text is refused; the edit stays open.
    Q_INVOKABLE bool submitText(const QString &text);
    // OK on an item of the open page.
    Q_INVOKABLE void togglePicked(int index);
    // Back: leaves the edit or the page (a page of several marks saves them), then the rows,
    // then asks for the window to close.
    Q_INVOKABLE void back();

Q_SIGNALS:
    void sectionChanged();
    void rowsChanged();
    void areaChanged();
    void hintsChanged();
    void messageChanged();
    void busyChanged();
    void pickerChanged();
    void closeRequested();
    // Ambient was started from "Preview now"; the window steps aside until it ends.
    void previewStarted();

private:
    enum class Area { Sections, Rows, Page, Edit };
    struct PickerItem {
        QString id;
        QString name;
        bool selected = false;
    };

    QString keyAt(int row) const;
    QString valueText(const QString &key, const QJsonValue &value) const;
    bool apply(const QJsonObject &arguments);
    bool applyValue(const QString &key, const QJsonValue &value);
    void setArea(Area area);
    void setMessage(const QString &message);
    void setBusy(bool busy);
    void setEditing(const QString &key);
    void runAction(const QString &key);
    void confirmed(const QString &action);
    void testConnection();
    void preview();
    void openOptions(const QString &key);
    void openPicker(const QString &key);
    void showPage(const QString &key, bool multi, const QList<PickerItem> &items);
    void closePage();
    bool saveSecrets(const Secrets &secrets);

    Controller &m_controller;
    SettingsStore &m_store;
    ImmichClient &m_immich;
    SettingsHooks m_hooks;
    Secrets m_secrets;
    QStringList m_collectionIds;
    QStringList m_collectionNames;
    QString m_message;
    bool m_busy = false;
    bool m_bridgePresent = false;
    int m_section = 0;
    int m_row = 0;
    int m_repeats = 0; // Left or Right held down
    Area m_area = Area::Rows;
    QString m_editing;
    QString m_picker;
    QString m_action; // the action a confirmation page asks about
    bool m_multi = false;
    QList<PickerItem> m_items;
    QStringList m_unlisted; // chosen ids the server did not list; kept
};

// The text of an Immich result for the settings window; `permission` names what a 403 lacked.
QString connectionMessage(ImmichResult result, const QString &permission);

} // namespace ambient
