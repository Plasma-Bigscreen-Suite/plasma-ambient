// The settings window's model and its navigation, for a remote with six keys: Up, Down, Left,
// Right, OK and Back. The window has a status card, a column of sections, the selected section's
// rows, and sub-pages (the values of a choice, the entries of a list, the Immich albums, people or
// tags to mark, a text entry, a confirmation). Every key goes to key(); this class decides what it
// does, so the view (qml/Settings.qml) only shows what is exposed here. It is the suite's settings
// pattern, shared with Glance and Assist.
//
// Every change goes through the validation of `configure` and Controller::applySettings, which
// saves and applies it at once. The Immich key is write-only: no property, row or signal ever
// carries it.
#pragma once

#include "resolution.h"
#include "scenery.h"
#include "settingsstore.h"

#include <QColor>
#include <QObject>
#include <QRectF>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include <functional>

namespace ambient {

class Controller;
class ImmichClient;
class MotionScenery;
class SceneThumbnails;
class Updates;
struct NamedId;
enum class ImmichResult;

// What the settings window needs from the rest of the service.
struct SettingsHooks {
    // A new Immich server and key (or none) was saved. This and clearCache may be empty.
    std::function<void(const Secrets &)> applySecrets;
    // The bytes in the media cache, and emptying it.
    std::function<qint64()> cacheBytes;
    std::function<void()> clearCache;
    // The output's physical pixel size, for the picture quality row; may be empty.
    std::function<QSize()> screenPixels;
    // Motion scenery: its catalogue, streams and offline copies. Without it (screenshots) the
    // scene rows say so.
    MotionScenery *scenery = nullptr;
    // The browser's thumbnails, kept in memory; may be absent.
    SceneThumbnails *thumbnails = nullptr;
};

class SettingsController : public QObject {
    Q_OBJECT
    // Lines {"label", "value"}: version, service, bridge, Immich, the cache.
    Q_PROPERTY(QVariantList status READ status NOTIFY statusChanged)
    // The sections {"title", "icon"} and the selected one.
    Q_PROPERTY(QVariantList sections READ sections CONSTANT)
    Q_PROPERTY(int section READ section NOTIFY focusChanged)
    // "sections", "rows", "choices", "list", "picker", "entry", "confirm", or for motion scenery
    // "scenes" (the browser), "scene" (one scene's actions, in `items`) and "watch" (its preview).
    Q_PROPERTY(QString page READ page NOTIFY focusChanged)
    // The selected section's rows {"key", "label", "hint", "value", "kind", "enabled"}. Kinds:
    // "switch", "choice", "stepper", "list", "action", "text", "secret", "picker", "date".
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)
    Q_PROPERTY(int row READ row NOTIFY focusChanged)
    // A sub-page: its title, one line about it, its items {"label", "selected", "destructive"}
    // and the focused item.
    Q_PROPERTY(QString pageTitle READ pageTitle NOTIFY focusChanged)
    Q_PROPERTY(QString pageHint READ pageHint NOTIFY focusChanged)
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
    Q_PROPERTY(int item READ item NOTIFY focusChanged)
    // The text entry: the text it starts from (the server address or the date; never the key;
    // fieldReset() asks the view to put it in), example text, Qt::InputMethodHints for the
    // on-screen keyboard, and whether it is a secret.
    Q_PROPERTY(QString editText READ editText NOTIFY focusChanged)
    Q_PROPERTY(QString editPlaceholder READ editPlaceholder NOTIFY focusChanged)
    Q_PROPERTY(int editHints READ editHints NOTIFY focusChanged)
    Q_PROPERTY(bool editSecret READ editSecret NOTIFY focusChanged)
    // The entry's buttons under the field ("Save", "Clear" where an empty value means something,
    // "Cancel") and the one with the focus; -1 while the text field has it.
    Q_PROPERTY(QStringList entryButtons READ entryButtons NOTIFY focusChanged)
    Q_PROPERTY(int entryButton READ entryButton NOTIFY focusChanged)
    // Whether the on-screen keyboard was asked for (OK on the text field), and the part of the
    // window it covers while it is (empty otherwise, or when the input method does not say).
    Q_PROPERTY(bool keyboardShown READ keyboardShown NOTIFY keyboardChanged)
    Q_PROPERTY(QRectF keyboardRect READ keyboardRect NOTIFY keyboardChanged)
    // What OK, Back, Left and Right do now, for the hint bar.
    Q_PROPERTY(QString hint READ hint NOTIFY focusChanged)
    // The last result or problem, one line; cleared on every page change.
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    // An Immich request is under way.
    Q_PROPERTY(bool busy READ busy NOTIFY messageChanged)
    // The preview of the screen with the current settings, shown for the sections whose settings
    // are visual: {"clock", "date", "music"} (bools), "style" (the caption), the places of the
    // clock block and the credits ("clockX", "clockY", "creditsX", "creditsY": 0, 0.5 or 1),
    // the text "color" and the "scrim". While it is shown it steps through the moves every 3 s.
    Q_PROPERTY(bool previewShown READ previewShown NOTIFY focusChanged)
    Q_PROPERTY(QVariantMap preview READ preview NOTIFY previewChanged)
    // The window follows the motion and overscan settings too.
    Q_PROPERTY(int motionMs READ motionMs NOTIFY rowsChanged)
    Q_PROPERTY(double overscan READ overscan NOTIFY rowsChanged)
    // The Advanced section's card about updates: lines {"label", "value"} for the installed
    // release, the one waiting and why, and the last check.
    Q_PROPERTY(bool updateInfoShown READ updateInfoShown NOTIFY focusChanged)
    Q_PROPERTY(QVariantList updateInfo READ updateInfo NOTIFY rowsChanged)
    // The motion scenery browser: {"id", "title", "place", "details" (length, size and
    // resolution of the copy that would play), "attribution", "thumbnail" (an image:// URL),
    // "chosen", "offline" (Downloaded, the progress, or "")}; `item` is the focused one.
    Q_PROPERTY(QVariantList scenes READ scenes NOTIFY scenesChanged)
    // The preview: what the window plays (a stream through memory, or the offline copy), muted.
    Q_PROPERTY(QUrl watchSource READ watchSource NOTIFY focusChanged)
    // The system's highlight colour, for the focus.
    Q_PROPERTY(QColor accent READ accent CONSTANT)

public:
    SettingsController(Controller &controller, SettingsStore &store, ImmichClient &immich,
        Updates &updates, SettingsHooks hooks, QObject *parent = nullptr);
    // A preview still playing ends with the window.
    ~SettingsController() override;

    QVariantList status() const;
    QVariantList sections() const;
    int section() const;
    QString page() const;
    QVariantList rows() const;
    int row() const;
    QString pageTitle() const;
    QString pageHint() const;
    QVariantList items() const;
    int item() const;
    QString editText() const;
    QString editPlaceholder() const;
    int editHints() const;
    bool editSecret() const;
    QStringList entryButtons() const;
    int entryButton() const;
    bool keyboardShown() const;
    QRectF keyboardRect() const;
    QString hint() const;
    QString message() const;
    bool busy() const;
    bool previewShown() const;
    QVariantMap preview() const;
    int motionMs() const;
    double overscan() const;
    bool updateInfoShown() const;
    QVariantList updateInfo() const;
    QColor accent() const;
    QVariantList scenes() const;
    QUrl watchSource() const;

    // Whether the suite's bridge is on the bus.
    void setBridgePresent(bool present);
    // Puts the cursor on the row of `key` (its section, page "rows"); false when there is none.
    // For tests and screenshots: the remote gets there with key().
    bool locate(const QString &key);
    // The preview's next move; also called by its timer. Nothing while the preview is hidden.
    void advancePreview();

    // A key from the remote (Qt::Key); `autoRepeat` while it is held. true when it was used.
    Q_INVOKABLE bool key(int key, bool autoRepeat = false);
    // Save in the text entry. false (and a message) when the text is refused; the entry stays open.
    Q_INVOKABLE bool submitText(const QString &text);
    // The text field's text, after every change. Kept only while the entry is open.
    Q_INVOKABLE void edited(const QString &text);
    // The preview could not play (the player's error): back to the list, with a message.
    Q_INVOKABLE void watchFailed();
    // The part of the window the on-screen keyboard covers, as the input method reports it.
    void setKeyboardRect(const QRectF &rect);

Q_SIGNALS:
    void statusChanged();
    void rowsChanged();
    void itemsChanged();
    void focusChanged();
    void messageChanged();
    void keyboardChanged();
    // The view puts editText into the text field.
    void fieldReset();
    void closeRequested();
    void previewChanged();
    void scenesChanged();
    // Ambient was started from "Preview now"; the window steps aside until it ends.
    void previewStarted();

private:
    enum class Page { Sections, Rows, Choices, List, Picker, Entry, Confirm, Scenes, Scene, Watch };
    struct Marked {
        QString id;
        QString name;
        bool selected = false;
    };

    QString currentKey() const;
    QString currentKind() const;
    QString valueText(const QString &key, const QJsonValue &value) const;
    QString pictureHint(const QString &key) const;
    QStringList listValues() const;
    int itemCount() const;
    bool apply(const QJsonObject &arguments);
    bool applyValue(const QString &key, const QJsonValue &value);
    void setMessage(const QString &message);
    void setBusy(bool busy);
    void changed();
    void go(Page page, int item = 0);
    void move(int *index, int delta, int count);
    QString startText() const;
    bool entryKey(int key);
    void leaveEntry();
    void focusEntry(int button);
    void pressEntryButton();
    void showKeyboard(bool shown);
    void setKeyboardShown(bool shown);
    void save();
    void step(int delta, bool autoRepeat);
    void activateRow();
    void openChoices();
    void chooseItem();
    void chooseListItem();
    void toggleMark();
    void ask(const QString &action, const QString &question, const QString &button);
    void confirmed();
    void testConnection();
    void startPreview();
    void openPicker();
    void setAutoUpdate(bool on);
    void updateNow();
    void savePicker();
    bool saveSecrets(const Secrets &secrets);
    const Scene *focusedScene() const;
    QString sceneText() const;
    QString sceneDetails(const Scene &scene) const;
    QVariantList sceneActions() const;
    void openScenes();
    void sceneAction();
    void chooseScene();
    void startWatch();
    void stopWatch();

    Controller &m_controller;
    SettingsStore &m_store;
    ImmichClient &m_immich;
    Updates &m_updates;
    SettingsHooks m_hooks;
    PictureCounts m_counts;
    Secrets m_secrets;
    QStringList m_collectionIds;
    QStringList m_collectionNames;
    Page m_page = Page::Sections;
    int m_section = 0;
    int m_row = 0;
    int m_item = 0;
    int m_repeats = 0;
    Page m_entryFrom = Page::Rows; // where Back from the text entry goes
    // The text entry: the focused button (-1: the field), the on-screen keyboard, the text the
    // field started from, its text now, and its text when the field last got the focus or was
    // last saved (OK saves only a changed text; on an unchanged one it opens the keyboard).
    int m_entryButton = -1;
    bool m_keyboardShown = false;
    QRectF m_keyboardRect;
    QString m_editStart;
    QString m_typed;
    QString m_baseline;
    // The confirmation: what it does, its question and its button; and where it came from.
    QString m_confirmAction;
    QString m_confirmQuestion;
    QString m_confirmButton;
    Page m_confirmFrom = Page::Rows;
    int m_confirmItem = 0;
    // The open picker's entries, and chosen ids the server did not list (kept).
    QList<Marked> m_marked;
    QStringList m_unlisted;
    QString m_message;
    bool m_busy = false;
    bool m_bridgePresent = false;
    QTimer m_previewTimer;
    int m_previewStep = 0;
    // Motion scenery: the scene whose actions show, and the preview's stream.
    int m_scene = 0;
    QUrl m_watch;
    bool m_watchStreamed = false;
};

// The text of an Immich result for the settings window; `permission` names what a 403 lacked.
QString connectionMessage(ImmichResult result, const QString &permission);

} // namespace ambient
