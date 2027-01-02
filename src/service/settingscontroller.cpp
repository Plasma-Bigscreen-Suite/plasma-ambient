#include "settingscontroller.h"

#include "burnin.h"
#include "controller.h"
#include "immich.h"
#include "immichclient.h"
#include "motion.h"
#include "motionscenery.h"
#include "offlinestore.h"
#include "scenethumbnails.h"
#include "scenic.h"
#include "settings.h"
#include "streamrelay.h"
#include "updates.h"

#include <QDateTime>
#include <QGuiApplication>
#include <QInputMethod>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QLoggingCategory>
#include <QPalette>
#include <QPointer>
#include <QUuid>

#include <algorithm>
#include <array>

Q_LOGGING_CATEGORY(lcSettingsWindow, "ambient.settings")

namespace ambient {

namespace {

using namespace Qt::StringLiterals;

struct SectionSpec {
    const char *title;
    const char *icon;
};

constexpr std::array kSections {
    SectionSpec { "General", "preferences-desktop-screensaver" },
    SectionSpec { "Pictures", "image-x-generic" },
    SectionSpec { "On screen", "preferences-desktop-display" },
    SectionSpec { "Immich", "photo" },
    SectionSpec { "Advanced", "preferences-other" },
};

struct RowSpec {
    const char *key;
    const char *label;
    const char *kind;
    int section;
    const char *hint;
};

// Every row, section by section. A setting's key is its key in the settings file.
constexpr std::array kRows {
    RowSpec { "preview", "Preview now", "action", 0,
        "Starts Ambient now; any key ends it and comes back here" },
    RowSpec { "enabled", "Start when idle", "switch", 0,
        "Off: Ambient starts only when asked (Preview, a command, Home Assistant)" },
    RowSpec { "idle_timeout", "Start after", "stepper", 0,
        "How long without a key press before Ambient starts" },
    RowSpec { "idle_source", "Keep-awake requests", "choice", 0,
        "Whether an application asking the screen to stay on keeps Ambient away" },
    RowSpec { "paused_video_timeout", "Paused video waits", "stepper", 0,
        "How long a paused video keeps Ambient away" },
    RowSpec { "source", "Pictures from", "choice", 1,
        "Scenic pictures from Wikimedia Commons and NASA, or your own Immich photos" },
    RowSpec { "scenery", "Scenery", "choice", 1,
        "Photos, or moving footage of shores, streams and waterfalls, streamed while it shows" },
    RowSpec { "scene", "Scene", "scenes", 1,
        "Browse and preview the footage, choose a scene, or download one for offline use" },
    RowSpec { "collection", "Collection", "choice", 1, "Which scenic pictures to show" },
    RowSpec { "min_resolution", "Picture quality", "choice", 1,
        "Leaves out pictures smaller than this, which look soft on a large screen" },
    RowSpec { "picture_shape", "Pictures to show", "choice", 1,
        "Panoramas only: the wide pictures that travel across the screen" },
    RowSpec { "style", "Motion style", "choice", 1, "How each picture moves while it shows" },
    RowSpec { "interval", "Each picture for", "stepper", 1,
        "How long one picture stays before the next" },
    RowSpec { "show_clock", "Clock", "switch", 2, "Shows the time in a corner" },
    RowSpec { "show_date", "Date", "switch", 2, "Shows the date under the clock" },
    RowSpec { "show_music", "Playing song", "switch", 2,
        "Shows the song that is playing, with its cover" },
    RowSpec { "motion", "Movement", "choice", 2,
        "Less movement in Ambient and in this window; None keeps everything still" },
    RowSpec { "overscan", "Edge margin", "stepper", 2,
        "Keeps text clear of the screen's edges; this window follows it" },
    RowSpec { "burn_in_protection", "Burn-in protection", "choice", 2,
        "Moves the clock and credits and changes their colour, so nothing stays lit in one place;"
        " sets the three rows below" },
    RowSpec { "clock_position", "Clock position", "choice", 2,
        "Moving: a new place at every picture, the credits on the other side; or one fixed place" },
    RowSpec { "text_color", "Text colour", "choice", 2,
        "Shifting: soft tints that change at every move; Dim: darker, for OLED screens" },
    RowSpec { "relocate_minutes", "Move at least every", "stepper", 2,
        "The clock and credits move at every picture, and at least this often" },
    RowSpec { "immich_server", "Immich server", "text", 3,
        "The address of your Immich server, for example https://photos.example.org" },
    RowSpec { "immich_key", "Immich API key", "secret", 3,
        "An API key made in Immich (Account settings, API keys); never shown again" },
    RowSpec { "test_connection", "Test connection", "action", 3,
        "Asks the server for photos, albums and people with this key" },
    RowSpec { "albums", "Albums", "picker", 3,
        "Only photos in these albums; none chosen means all photos" },
    RowSpec {
        "people", "People", "picker", 3, "Only photos of these people; none chosen means anyone" },
    RowSpec { "people_match", "With several people", "choice", 3,
        "Whether a photo needs any or all of the chosen people" },
    RowSpec {
        "tags", "Tags", "picker", 3, "Only photos with any of these tags; none chosen means any" },
    RowSpec {
        "favorites", "Favourites only", "switch", 3, "Only photos marked as favourite in Immich" },
    RowSpec { "taken_after", "Taken after", "date", 3, "Only photos taken on or after this date" },
    RowSpec {
        "taken_before", "Taken before", "date", 3, "Only photos taken on or before this date" },
    RowSpec { "media", "Show", "choice", 3, "Photos, videos, or both" },
    RowSpec { "expose_photo_details", "Share photo details", "switch", 3,
        "Lets Home Assistant read the title and place of the photo on screen" },
    RowSpec { "forget_immich", "Forget Immich", "action", 3,
        "Deletes the server address and the key from this television" },
    RowSpec { "auto_update", "Nightly update", "switch", 4,
        "Installs new releases at night and at start" },
    RowSpec { "update_now", "Update now", "action", 4, "Looks for a newer release now" },
    RowSpec { "cache_limit_mb", "Space for pictures", "stepper", 4,
        "The most disk space downloaded pictures may take" },
    RowSpec { "music_players", "Music players", "list", 4,
        "Players whose playback does not keep Ambient away (MPRIS names)" },
    RowSpec { "ignored_inhibitors", "Ignored keep-awake apps", "list", 4,
        "Applications whose keep-awake requests are ignored" },
    RowSpec { "clear_cache", "Clear cache", "action", 4,
        "Deletes the downloaded pictures; new ones are fetched while Ambient runs" },
    RowSpec { "reset_all", "Reset all settings", "action", 4,
        "Every setting back to its default; the Immich server and key stay" },
};

QList<const RowSpec *> sectionRows(int section)
{
    QList<const RowSpec *> rows;
    for (const RowSpec &spec : kRows) {
        if (spec.section == section)
            rows.append(&spec);
    }
    return rows;
}

const RowSpec *findRow(const QString &key)
{
    for (const RowSpec &spec : kRows) {
        if (key == QLatin1String(spec.key))
            return &spec;
    }
    return nullptr;
}

QString kindOf(const QString &key)
{
    return QString::fromLatin1(findRow(key)->kind);
}

QString labelOf(const QString &key)
{
    return QString::fromLatin1(findRow(key)->label);
}

const QHash<QString, QString> &choiceLabels()
{
    static const QHash<QString, QString> labels {
        { u"scenery/photos"_s, u"Photos"_s },
        { u"scenery/motion"_s, u"Moving footage"_s },
        { u"source/scenic"_s, u"Scenic collections"_s },
        { u"source/immich"_s, u"Immich"_s },
        { u"min_resolution/any"_s, u"Any"_s },
        { u"min_resolution/hd"_s, u"HD or better"_s },
        { u"min_resolution/4k"_s, u"4K or better"_s },
        { u"min_resolution/screen"_s, u"At least this screen"_s },
        { u"picture_shape/any"_s, u"All"_s },
        { u"picture_shape/panorama"_s, u"Panoramas only"_s },
        { u"style/kenburns"_s, u"Aerial"_s },
        { u"style/pan"_s, u"Pan"_s },
        { u"style/crossfade"_s, u"Cross-fade"_s },
        { u"style/still"_s, u"Still"_s },
        { u"style/panorama"_s, u"Pan panoramas only"_s },
        { u"motion/full"_s, u"Full"_s },
        { u"motion/reduced"_s, u"Reduced"_s },
        { u"motion/none"_s, u"None"_s },
        { u"people_match/any"_s, u"Any of them"_s },
        { u"people_match/all"_s, u"All of them"_s },
        { u"media/photos"_s, u"Photos"_s },
        { u"media/videos"_s, u"Videos"_s },
        { u"media/both"_s, u"Photos and videos"_s },
        { u"idle_source/honour_inhibitors"_s, u"Respected"_s },
        { u"idle_source/input_only"_s, u"Ignored"_s },
        { u"burn_in_protection/off"_s, u"Off"_s },
        { u"burn_in_protection/standard"_s, u"Standard"_s },
        { u"burn_in_protection/strong"_s, u"Strong"_s },
        { u"clock_position/moving"_s, u"Moving"_s },
        { u"clock_position/top_left"_s, u"Top left"_s },
        { u"clock_position/top"_s, u"Top"_s },
        { u"clock_position/top_right"_s, u"Top right"_s },
        { u"clock_position/right"_s, u"Right"_s },
        { u"clock_position/bottom_right"_s, u"Bottom right"_s },
        { u"clock_position/bottom"_s, u"Bottom"_s },
        { u"clock_position/bottom_left"_s, u"Bottom left"_s },
        { u"clock_position/left"_s, u"Left"_s },
        { u"text_color/white"_s, u"White"_s },
        { u"text_color/shifting"_s, u"Shifting"_s },
        { u"text_color/dim"_s, u"Dim"_s },
    };
    return labels;
}

// The values Left, Right and the choices page go through.
QList<QJsonValue> optionsOf(const QString &key, const QStringList &collections)
{
    QList<QJsonValue> options;
    if (key == "collection"_L1) {
        for (const QString &id : collections)
            options.append(id);
    } else if (kindOf(key) == "choice"_L1) {
        for (const QString &choice : QString::fromLatin1(findSettingKey(key)->choices).split(u'|'))
            options.append(choice);
    } else {
        QList<int> steps { 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536 };
        if (key == "interval"_L1)
            steps = { 5, 10, 15, 20, 30, 45, 60, 90, 120, 180, 300, 600, 900, 1800, 3600 };
        else if (key == "idle_timeout"_L1)
            steps = { 30, 60, 120, 180, 300, 600, 900, 1200, 1800, 2700, 3600, 7200, 14400, 28800,
                86400 };
        else if (key == "paused_video_timeout"_L1)
            steps = { 0, 30, 60, 120, 300, 600, 900, 1800, 3600, 7200, 14400, 43200, 86400 };
        else if (key == "overscan"_L1)
            steps = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
        else if (key == "relocate_minutes"_L1)
            steps = { 1, 2, 3, 4, 5, 10, 15, 20, 30, 45, 60 };
        for (const int step : steps)
            options.append(step);
    }
    return options;
}

QString duration(int seconds)
{
    if (seconds < 60)
        return u"%1 s"_s.arg(seconds);
    if (seconds < 3600)
        return seconds % 60 == 0 ? u"%1 min"_s.arg(seconds / 60)
                                 : u"%1 min %2 s"_s.arg(seconds / 60).arg(seconds % 60);
    return seconds % 3600 == 0 ? u"%1 h"_s.arg(seconds / 3600)
                               : u"%1 h %2 min"_s.arg(seconds / 3600).arg(seconds % 3600 / 60);
}

QString size(qint64 megabytes)
{
    if (megabytes < 1024)
        return u"%1 MB"_s.arg(megabytes);
    return u"%1 GB"_s.arg(QString::number(megabytes / 1024.0, 'g', 3));
}

QString updateStateText(Updates::State state)
{
    switch (state) {
    case Updates::State::On:
        return u"On"_s;
    case Updates::State::Off:
        return u"Off"_s;
    case Updates::State::Missing:
        return u"Not installed"_s;
    case Updates::State::Unknown:
        break;
    }
    return u"Unknown"_s;
}

QString permissionOf(const QString &picker)
{
    if (picker == "albums"_L1)
        return u"album.read"_s;
    return picker == "people"_L1 ? u"person.read"_s : u"tag.read"_s;
}

QVariantMap entry(const QString &label, bool selected = false, bool destructive = false)
{
    return { { u"label"_s, label }, { u"selected"_s, selected },
        { u"destructive"_s, destructive } };
}

bool isOk(int key)
{
    return key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Select;
}

bool isBack(int key)
{
    return key == Qt::Key_Escape || key == Qt::Key_Back || key == Qt::Key_Backspace;
}

} // namespace

QString connectionMessage(ImmichResult result, const QString &permission)
{
    switch (result) {
    case ImmichResult::Ok:
        return u"Connected"_s;
    case ImmichResult::NotConfigured:
        return u"Enter the server and the key first"_s;
    case ImmichResult::Unreachable:
        return u"The server cannot be reached"_s;
    case ImmichResult::Unauthorized:
        return u"The server refused the key"_s;
    case ImmichResult::Forbidden:
        return u"The key lacks the permission %1"_s.arg(permission);
    case ImmichResult::Failed:
        break;
    }
    return u"The server gave an unexpected answer"_s;
}

SettingsController::~SettingsController()
{
    stopWatch();
}

SettingsController::SettingsController(Controller &controller, SettingsStore &store,
    ImmichClient &immich, Updates &updates, SettingsHooks hooks, QObject *parent)
    : QObject(parent), m_controller(controller), m_store(store), m_immich(immich),
      m_updates(updates), m_hooks(std::move(hooks)), m_secrets(m_store.loadSecrets())
{
    for (const Collection &collection : scenicCollections()) {
        m_collectionIds.append(collection.id);
        m_collectionNames.append(collection.name);
    }
    connect(&m_controller, &Controller::settingsChanged, this, &SettingsController::changed);
    connect(&m_controller, &Controller::stateChanged, this, &SettingsController::statusChanged);
    // The picture quality row counts the kept pictures that are good enough.
    connect(&m_controller, &Controller::stateChanged, this, [this] {
        if (m_controller.pictureCounts() == m_counts)
            return;
        m_counts = m_controller.pictureCounts();
        Q_EMIT rowsChanged();
    });
    m_counts = m_controller.pictureCounts();
    connect(&m_immich, &ImmichClient::connectedChanged, this, &SettingsController::statusChanged);
    connect(&m_updates, &Updates::stateChanged, this, &SettingsController::rowsChanged);
    m_previewTimer.setInterval(3000);
    connect(&m_previewTimer, &QTimer::timeout, this, &SettingsController::advancePreview);
    m_previewTimer.start();
    // The on-screen keyboard closed by its own key, and the part of the window it covers.
    QInputMethod *inputMethod = QGuiApplication::inputMethod();
    connect(inputMethod, &QInputMethod::visibleChanged, this, [this] {
        if (!QGuiApplication::inputMethod()->isVisible())
            setKeyboardShown(false);
    });
    connect(inputMethod, &QInputMethod::keyboardRectangleChanged, this,
        [this] { setKeyboardRect(QGuiApplication::inputMethod()->keyboardRectangle()); });
    if (m_hooks.scenery) {
        // A download's progress shows in the browser and on the scene's page.
        OfflineStore &offline = m_hooks.scenery->offline();
        connect(&offline, &OfflineStore::progressChanged, this, [this] {
            Q_EMIT scenesChanged();
            Q_EMIT itemsChanged();
        });
        connect(&offline, &OfflineStore::finished, this,
            [this](const QString &scene, bool ok, const QString &problem) {
                const Scene *known = m_hooks.scenery->catalogue().find(scene);
                setMessage(ok ? u"Downloaded %1 for offline use"_s.arg(known->title) : problem);
            });
        connect(&m_hooks.scenery->relay(), &StreamRelay::failed, this, [this](const QUrl &local) {
            if (local == m_watch)
                watchFailed();
        });
    }
    if (m_hooks.thumbnails)
        connect(
            m_hooks.thumbnails, &SceneThumbnails::ready, this, &SettingsController::scenesChanged);
}

// The settings changed (here or through `configure`): everything that shows them follows.
void SettingsController::changed()
{
    Q_EMIT rowsChanged();
    Q_EMIT previewChanged();
    Q_EMIT statusChanged();
    Q_EMIT itemsChanged();
}

QVariantList SettingsController::status() const
{
    const auto line = [](const QString &label, const QString &value) {
        return QVariantMap { { u"label"_s, label }, { u"value"_s, value } };
    };
    QString immich = u"Not set up"_s;
    if (m_immich.configured())
        immich = m_immich.connected() ? u"Connected"_s : u"Not connected yet"_s;
    return {
        line(u"Version"_s, m_controller.version()),
        line(u"Service"_s,
            m_controller.session() == Session::None ? u"Running"_s : u"Showing pictures"_s),
        line(u"Bridge"_s, m_bridgePresent ? u"Running"_s : u"Not running"_s),
        line(u"Immich"_s, immich),
        line(u"Pictures kept"_s,
            u"%1 of %2"_s.arg(
                size(m_hooks.cacheBytes() >> 20), size(m_controller.settings().cacheLimitMb()))),
    };
}

QVariantList SettingsController::sections() const
{
    QVariantList sections;
    for (const SectionSpec &spec : kSections) {
        sections.append(QVariantMap { { u"title"_s, QString::fromLatin1(spec.title) },
            { u"icon"_s, QString::fromLatin1(spec.icon) } });
    }
    return sections;
}

int SettingsController::section() const
{
    return m_section;
}

int SettingsController::row() const
{
    return m_row;
}

int SettingsController::item() const
{
    return m_item;
}

bool SettingsController::busy() const
{
    return m_busy;
}

QString SettingsController::message() const
{
    return m_message;
}

QString SettingsController::page() const
{
    switch (m_page) {
    case Page::Sections:
        return u"sections"_s;
    case Page::Rows:
        return u"rows"_s;
    case Page::Choices:
        return u"choices"_s;
    case Page::List:
        return u"list"_s;
    case Page::Picker:
        return u"picker"_s;
    case Page::Entry:
        return u"entry"_s;
    case Page::Confirm:
        return u"confirm"_s;
    case Page::Scenes:
        return u"scenes"_s;
    case Page::Scene:
        return u"scene"_s;
    case Page::Watch:
        break;
    }
    return u"watch"_s;
}

QString SettingsController::currentKey() const
{
    return QString::fromLatin1(sectionRows(m_section).at(m_row)->key);
}

QString SettingsController::currentKind() const
{
    return kindOf(currentKey());
}

bool SettingsController::locate(const QString &key)
{
    const RowSpec *spec = findRow(key);
    if (!spec)
        return false;
    m_section = spec->section;
    m_row = int(sectionRows(m_section).indexOf(spec));
    Q_EMIT rowsChanged();
    go(Page::Rows);
    return true;
}

// How a setting's value reads, in a row, on its page and in the hints.
QString SettingsController::valueText(const QString &key, const QJsonValue &value) const
{
    const QString kind = kindOf(key);
    if (kind == "switch"_L1)
        return value.toBool() ? u"On"_s : u"Off"_s;
    if (key == "collection"_L1)
        return m_collectionNames.value(m_collectionIds.indexOf(value.toString()));
    if (kind == "choice"_L1)
        return choiceLabels().value(key + u'/' + value.toString());
    if (key == "cache_limit_mb"_L1)
        return size(value.toInt());
    if (key == "overscan"_L1)
        return u"%1 %"_s.arg(value.toInt());
    if (key == "relocate_minutes"_L1)
        return duration(value.toInt() * 60);
    if (key == "paused_video_timeout"_L1 && value.toInt() == 0)
        return u"Not at all"_s;
    if (kind == "stepper"_L1)
        return duration(value.toInt());
    if (kind == "date"_L1)
        return value.isNull() ? u"Any date"_s : value.toString();
    if (kind == "scenes"_L1) {
        if (!m_hooks.scenery || m_hooks.scenery->catalogue().scenes.isEmpty())
            return u"Not available"_s;
        const Catalogue &catalogue = m_hooks.scenery->catalogue();
        const Scene *scene = catalogue.find(value.toString());
        return scene ? scene->title : catalogue.scenes.first().title;
    }
    const qsizetype count = value.toArray().size();
    if (kind == "list"_L1)
        return count == 0 ? u"None"_s : u"%1 names"_s.arg(count);
    // A picker.
    if (count > 0)
        return u"%1 chosen"_s.arg(count);
    return key == "albums"_L1 ? u"All"_s : key == "people"_L1 ? u"Anyone"_s : u"Any"_s;
}

// What the quality and shape settings leave of the kept pictures; with nothing kept, or with the
// row's own setting at its "any", what the setting is.
QString SettingsController::pictureHint(const QString &key) const
{
    const QString resolution = m_controller.settings().minResolution();
    const bool panoramas = m_controller.settings().pictureShape() == "panorama"_L1;
    const bool quality = key == "min_resolution"_L1;
    if ((quality ? resolution == "any"_L1 : !panoramas) || m_counts.total == 0) {
        QSize screen = m_hooks.screenPixels ? m_hooks.screenPixels() : QSize();
        if (quality && resolution == "screen"_L1 && !screen.isEmpty()) {
            return u"Only pictures that fill this screen's %1 x %2 pixels without enlarging"_s
                .arg(screen.width())
                .arg(screen.height());
        }
        if (!quality && panoramas) {
            if (screen.isEmpty())
                screen = kDefaultScreenPixels;
            const double ratio = double(screen.width()) / screen.height() / kPanoramaShare;
            return u"Only pictures at least %1 times as wide as tall, which travel across this "
                   "screen"_s.arg(QLocale::c().toString(ratio, 'f', 2));
        }
        return QString::fromLatin1(findRow(key)->hint);
    }
    // What the kept pictures have to be: "4K or better", "panoramas", "HD or better panoramas".
    QString what = resolution == "screen"_L1 ? u"as large as this screen"_s
        : resolution == "any"_L1 ? QString()
                                 : choiceLabels().value(u"min_resolution/"_s + resolution);
    if (panoramas) {
        what = what.isEmpty()           ? u"panoramas"_s
            : resolution == "screen"_L1 ? u"panoramas "_s + what
                                        : what + u" panoramas"_s;
    }
    if (m_counts.showingAll) {
        if (m_counts.eligible == 0)
            return u"No kept pictures are %1 yet; showing all"_s.arg(what);
        if (m_counts.eligible == 1)
            return u"Only 1 kept picture is %1 yet; showing all"_s.arg(what);
        return u"Only %1 kept pictures are %2 yet; showing all"_s.arg(m_counts.eligible).arg(what);
    }
    return u"%1 of %2 kept pictures are %3"_s.arg(m_counts.eligible).arg(m_counts.total).arg(what);
}

QVariantList SettingsController::rows() const
{
    const QJsonObject values = m_controller.settings().toJson();
    QVariantList rows;
    for (const RowSpec *spec : sectionRows(m_section)) {
        const QString key = QString::fromLatin1(spec->key);
        QString value;
        if (values.contains(key))
            value = valueText(key, values.value(key));
        else if (key == "immich_server"_L1)
            value = m_secrets.immichUrl.isEmpty() ? u"Not set"_s : m_secrets.immichUrl;
        else if (key == "immich_key"_L1)
            value = m_secrets.immichApiKey.isEmpty() ? u"Not set"_s : u"Saved"_s; // never any of it
        else if (key == "auto_update"_L1)
            value = updateStateText(m_updates.state());
        QString hint = QString::fromLatin1(spec->hint);
        if (key == "auto_update"_L1 && m_updates.state() == Updates::State::Missing)
            hint = u"The update timer is not installed here"_s;
        else if (key == "auto_update"_L1 && m_updates.state() == Updates::State::Unknown)
            hint = u"%1 has not said yet whether the update timer is on"_s.arg(m_updates.manager());
        if (key == "min_resolution"_L1 || key == "picture_shape"_L1)
            hint = pictureHint(key);
        if (key == "update_now"_L1 && !m_updates.waiting().isEmpty())
            hint = u"Switches to the staged %1 now"_s.arg(m_updates.waiting());
        const bool updates
            = m_updates.state() == Updates::State::On || m_updates.state() == Updates::State::Off;
        rows.append(QVariantMap { { u"key"_s, key },
            { u"label"_s, QString::fromLatin1(spec->label) }, { u"hint"_s, hint },
            { u"value"_s, value }, { u"kind"_s, QString::fromLatin1(spec->kind) },
            { u"enabled"_s, updates || (key != "auto_update"_L1 && key != "update_now"_L1) } });
    }
    return rows;
}

QStringList SettingsController::listValues() const
{
    return m_controller.settings().toJson().value(currentKey()).toVariant().toStringList();
}

QVariantList SettingsController::items() const
{
    QVariantList items;
    if (m_page == Page::Choices) {
        const QString key = currentKey();
        const QJsonValue current = m_controller.settings().toJson().value(key);
        items.append(entry(u"Default: "_s + valueText(key, Settings().toJson().value(key))));
        if (currentKind() == "date"_L1) {
            items.append(entry(u"Enter a date…"_s, !current.isNull()));
        } else {
            for (const QJsonValue &option : optionsOf(key, m_collectionIds))
                items.append(entry(valueText(key, option), option == current));
        }
    } else if (m_page == Page::List) {
        const QStringList list = listValues();
        const QStringList standard
            = Settings().toJson().value(currentKey()).toVariant().toStringList();
        items.append(entry(u"Default: "_s + standard.join(u", "_s)));
        items.append(entry(u"Add…"_s));
        for (const QString &value : list)
            items.append(entry(value));
        if (!list.isEmpty())
            items.append(entry(u"Remove all"_s, false, true));
    } else if (m_page == Page::Picker) {
        items.append(entry(u"Default: "_s + valueText(currentKey(), QJsonArray())));
        for (const Marked &marked : m_marked)
            items.append(entry(marked.name, marked.selected));
    } else if (m_page == Page::Confirm) {
        items.append(entry(u"Cancel"_s));
        items.append(entry(m_confirmButton, false, true));
    } else if (m_page == Page::Scene) {
        items = sceneActions();
    }
    return items;
}

int SettingsController::itemCount() const
{
    return m_page == Page::Scenes ? int(m_hooks.scenery->catalogue().scenes.size())
                                  : int(items().size());
}

QString SettingsController::pageTitle() const
{
    if (m_page == Page::Confirm)
        return m_confirmQuestion;
    if (m_page == Page::Sections || m_page == Page::Rows)
        return QString();
    if (m_page == Page::Scenes)
        return u"Motion scenery"_s;
    if (m_page == Page::Scene || m_page == Page::Watch)
        return focusedScene()->title;
    if (m_page == Page::Entry && currentKind() == "list"_L1)
        return u"Add to %1"_s.arg(labelOf(currentKey()).toLower());
    return labelOf(currentKey());
}

QString SettingsController::pageHint() const
{
    if (m_page == Page::Confirm)
        return u"Cancel is selected; choose the other button to go ahead."_s;
    if (m_page == Page::Sections || m_page == Page::Rows)
        return QString();
    if (m_page == Page::Scenes || m_page == Page::Scene || m_page == Page::Watch)
        return sceneText();
    const QString hint = QString::fromLatin1(findRow(currentKey())->hint);
    if (m_page == Page::List)
        return hint
            + u" (%1 of %2)"_s.arg(listValues().size()).arg(findSettingKey(currentKey())->maximum);
    return hint;
}

QString SettingsController::editText() const
{
    return m_editStart;
}

QString SettingsController::startText() const
{
    const QString kind = currentKind();
    if (kind == "text"_L1)
        return m_secrets.immichUrl;
    // A date starts from the one set; the key and a new list entry from nothing.
    return kind == "date"_L1 ? m_controller.settings().toJson().value(currentKey()).toString()
                             : QString();
}

QStringList SettingsController::entryButtons() const
{
    // An empty server address forgets the server; an empty date is any date.
    const QString kind = currentKind();
    if (kind == "text"_L1 || kind == "date"_L1)
        return { u"Save"_s, u"Clear"_s, u"Cancel"_s };
    return { u"Save"_s, u"Cancel"_s };
}

QString SettingsController::editPlaceholder() const
{
    const QString kind = currentKind();
    if (kind == "text"_L1)
        return u"https://photos.example.org"_s;
    if (kind == "secret"_L1)
        return u"API key"_s;
    if (kind == "date"_L1)
        return u"2024-06-30, or empty for any date"_s;
    return currentKey() == "music_players"_L1 ? u"spotify"_s : u"org.kde.plasmashell"_s;
}

int SettingsController::editHints() const
{
    const QString kind = currentKind();
    Qt::InputMethodHints hints = Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText;
    if (kind == "text"_L1)
        hints |= Qt::ImhUrlCharactersOnly;
    else if (kind == "secret"_L1)
        hints |= Qt::ImhHiddenText | Qt::ImhSensitiveData;
    else if (kind == "date"_L1)
        hints |= Qt::ImhPreferNumbers;
    else
        hints |= Qt::ImhPreferLowercase;
    return int(hints);
}

bool SettingsController::editSecret() const
{
    return m_page == Page::Entry && currentKind() == "secret"_L1;
}

QString SettingsController::hint() const
{
    switch (m_page) {
    case Page::Sections:
        return u"Up/Down: section   OK or Right: open   Back: close"_s;
    case Page::Choices:
        return u"Up/Down: move   OK: choose   Back: cancel"_s;
    case Page::List:
        if (m_item == 0)
            return u"Up/Down: move   OK: back to the default   Back: done"_s;
        return m_item == 1 ? u"Up/Down: move   OK: add   Back: done"_s
                           : u"Up/Down: move   OK: remove   Back: done"_s;
    case Page::Picker:
        return m_item == 0 ? u"Up/Down: move   OK: back to the default   Back: done"_s
                           : u"Up/Down: move   OK: mark or unmark   Back: save"_s;
    case Page::Entry:
        if (m_entryButton >= 0)
            return u"Left/Right: choose   OK: %1   Up: text field   Back: cancel"_s.arg(
                entryButtons().at(m_entryButton).toLower());
        if (m_keyboardShown)
            return m_typed == m_baseline
                ? u"Type on the on-screen keyboard   Back: hide the keyboard"_s
                : u"Type on the on-screen keyboard   Enter: save   Back: hide the keyboard"_s;
        return m_typed == m_baseline
            ? u"Type on a keyboard   OK: on-screen keyboard   Down: Save   Back: cancel"_s
            : u"Type on a keyboard   OK: save   Down: Save   Back: cancel"_s;
    case Page::Confirm:
        return u"Up/Down: choose   OK: confirm   Back: cancel"_s;
    case Page::Scenes:
        return u"Up/Down: move   OK: open the scene   Back: done"_s;
    case Page::Scene:
        return u"Up/Down: move   OK: do it   Back: the list of scenes"_s;
    case Page::Watch:
        return u"OK: use this scene   Back: the list, without choosing"_s;
    case Page::Rows:
        break;
    }
    // A value's default goes with what the keys do.
    const QString key = currentKey();
    const QString kind = currentKind();
    const QJsonObject defaults = Settings().toJson();
    QString suffix = defaults.contains(key) && kind != "list"_L1
        ? u"   Default: "_s + valueText(key, defaults.value(key))
        : QString();
    if (key == "auto_update"_L1)
        suffix = u"   Default: On"_s; // as the installer leaves it
    if (kind == "switch"_L1)
        return u"OK: on/off   Left/Right: off/on   Back: sections"_s + suffix;
    if (kind == "choice"_L1)
        return u"Left/Right: change   OK: all choices   Back: sections"_s + suffix;
    if (kind == "stepper"_L1)
        return u"Left/Right: change (hold: faster)   OK: all values   Back: sections"_s + suffix;
    if (kind == "date"_L1)
        return u"OK: change   Left or Back: sections"_s + suffix;
    if (kind == "list"_L1)
        return u"OK: open the list   Left or Back: sections"_s;
    if (kind == "picker"_L1)
        return u"OK: choose from the server   Left or Back: sections"_s + suffix;
    if (kind == "text"_L1 || kind == "secret"_L1)
        return u"OK: type it   Left or Back: sections"_s;
    if (kind == "scenes"_L1)
        return u"OK: browse the scenes   Left or Back: sections"_s + suffix;
    return u"OK: do it   Left or Back: sections"_s;
}

bool SettingsController::previewShown() const
{
    // Not on a page of choices: its list takes the whole width, and the preview shows the saved
    // settings, not the focused choice.
    return (m_section == 1 || m_section == 2) && (m_page == Page::Sections || m_page == Page::Rows);
}

QVariantMap SettingsController::preview() const
{
    const Settings &settings = m_controller.settings();
    // The burn-in protection as it plays out: the place and colour of the blocks at the preview's
    // step, as over a bright picture.
    OverlayPlan plan;
    plan.configure(overlayParams(settings), 0);
    for (qint64 step = 0; step < m_previewStep; ++step) {
        plan.relocate(step * 20000);
        plan.tick(step * 20000 + 10000);
    }
    const QPointF clock = anchorAlignment(plan.anchor());
    const QPointF credits = anchorAlignment(creditsAnchor(plan.anchor()));
    const Rgb tint = plan.tint();
    QString caption = valueText(u"style"_s, settings.style());
    if (plan.params().moving)
        caption += u", text moves"_s;
    return { { u"clock"_s, settings.showClock() }, { u"date"_s, settings.showDate() },
        { u"music"_s, settings.showMusic() }, { u"style"_s, caption }, { u"clockX"_s, clock.x() },
        { u"clockY"_s, clock.y() }, { u"creditsX"_s, credits.x() }, { u"creditsY"_s, credits.y() },
        { u"color"_s, QColor::fromRgbF(float(tint.r), float(tint.g), float(tint.b)) },
        { u"scrim"_s, QColor::fromRgbF(0, 0, 0, float(scrimOpacity(tint, 1.0))) } };
}

void SettingsController::advancePreview()
{
    if (!previewShown())
        return;
    ++m_previewStep;
    Q_EMIT previewChanged();
}

int SettingsController::motionMs() const
{
    return parseMotion(m_controller.settings().motion()) == Motion::Full ? 150 : 0;
}

double SettingsController::overscan() const
{
    return m_controller.settings().overscan() / 100.0;
}

bool SettingsController::updateInfoShown() const
{
    return m_section == 4 && (m_page == Page::Sections || m_page == Page::Rows);
}

QVariantList SettingsController::updateInfo() const
{
    const UpdateRecord record = m_updates.record();
    const QString waiting = m_updates.waiting();
    QString checked = u"Never"_s;
    const QDateTime when = QDateTime::fromString(record.checked, Qt::ISODate);
    if (when.isValid())
        checked = when.toLocalTime().toString(u"yyyy-MM-dd HH:mm"_s) + u": "_s + record.result;
    const auto line = [](const QString &label, const QString &value) {
        return QVariantMap { { u"label"_s, label }, { u"value"_s, value } };
    };
    const QString installed
        = m_updates.installed() + (m_updates.builtHere() ? u", built here"_s : QString());
    return { line(u"Installed"_s, installed),
        line(u"Staged"_s,
            waiting.isEmpty()
                ? u"Nothing"_s
                : waiting + u", "_s + (record.reason.isEmpty() ? u"waiting"_s : record.reason)),
        line(u"Last check"_s, checked) };
}

QColor SettingsController::accent() const
{
    return QGuiApplication::palette().color(QPalette::Highlight);
}

void SettingsController::setBridgePresent(bool present)
{
    m_bridgePresent = present;
    Q_EMIT statusChanged();
}

void SettingsController::setMessage(const QString &message)
{
    m_message = message;
    Q_EMIT messageChanged();
}

void SettingsController::setBusy(bool busy)
{
    m_busy = busy;
    Q_EMIT messageChanged();
}

// Through the validation of `configure`; the window may also change the keys otherwise only the
// settings file sets.
bool SettingsController::apply(const QJsonObject &arguments)
{
    const ConfigureResult result
        = configure(m_controller.settings(), arguments, m_collectionIds, Origin::Local);
    if (!result.ok || !m_controller.applySettings(result.settings)) {
        setMessage(result.ok ? u"The settings could not be saved"_s : result.message);
        return false;
    }
    setMessage(u"Saved"_s);
    return true;
}

bool SettingsController::applyValue(const QString &key, const QJsonValue &value)
{
    if (key == "source"_L1 && value.toString() == "immich"_L1 && !m_immich.configured()) {
        setMessage(u"Enter the Immich server and key first"_s);
        return false;
    }
    return apply({ { key, value } });
}

void SettingsController::go(Page page, int item)
{
    // Leaving the preview ends its stream.
    if (m_page == Page::Watch && page != Page::Watch)
        stopWatch();
    // The on-screen keyboard goes with the text entry, and so does the text (a key typed into it
    // is not kept once the entry is left).
    if (m_keyboardShown)
        showKeyboard(false);
    m_page = page;
    m_item = item;
    m_entryButton = -1;
    m_editStart = page == Page::Entry ? startText() : QString();
    m_typed = m_editStart;
    m_baseline = m_editStart;
    setMessage(QString());
    Q_EMIT itemsChanged();
    Q_EMIT focusChanged();
    Q_EMIT fieldReset();
}

void SettingsController::move(int *index, int delta, int count)
{
    *index = std::clamp(*index + delta, 0, count - 1);
    Q_EMIT focusChanged();
}

bool SettingsController::key(int key, bool autoRepeat)
{
    if (!autoRepeat)
        m_repeats = 0;
    const int delta = key == Qt::Key_Up ? -1 : key == Qt::Key_Down ? 1 : 0;
    const bool sideways = key == Qt::Key_Left || key == Qt::Key_Right;
    const int side = key == Qt::Key_Left ? -1 : 1;
    if (m_page == Page::Sections) {
        if (delta != 0) {
            m_row = 0;
            move(&m_section, delta, int(kSections.size()));
            Q_EMIT rowsChanged();
        } else if (isOk(key) || key == Qt::Key_Right) {
            m_row = 0;
            go(Page::Rows);
        } else if (isBack(key)) {
            Q_EMIT closeRequested();
        } else {
            return false;
        }
    } else if (m_page == Page::Rows) {
        const QString kind = currentKind();
        const bool value = kind == "switch"_L1 || kind == "choice"_L1 || kind == "stepper"_L1;
        if (delta != 0)
            move(&m_row, delta, int(sectionRows(m_section).size()));
        else if (sideways && value)
            step(side, autoRepeat);
        else if (isOk(key))
            activateRow();
        else if (isBack(key) || key == Qt::Key_Left)
            go(Page::Sections);
        else
            return false;
    } else if (m_page == Page::Entry) {
        return entryKey(key);
    } else if (m_page == Page::Watch) {
        if (isOk(key))
            chooseScene();
        else if (isBack(key))
            go(Page::Scenes, m_scene);
        else
            return false;
    } else {
        if (delta != 0 || (sideways && m_page == Page::Confirm))
            move(&m_item, delta != 0 ? delta : side, itemCount());
        else if (isOk(key))
            chooseItem();
        else if (isBack(key) && m_page == Page::Confirm)
            go(m_confirmFrom, m_confirmItem);
        else if (isBack(key) && m_page == Page::Picker)
            savePicker();
        else if (isBack(key) && m_page == Page::Scene)
            go(Page::Scenes, m_scene);
        else if (isBack(key))
            go(Page::Rows);
        else
            return false;
    }
    return true;
}

void SettingsController::step(int delta, bool autoRepeat)
{
    const QString key = currentKey();
    const QJsonValue current = m_controller.settings().toJson().value(key);
    if (key == "auto_update"_L1) {
        if ((m_updates.state() == Updates::State::On) != (delta > 0))
            setAutoUpdate(delta > 0);
        return;
    }
    if (currentKind() == "switch"_L1) {
        if (current.toBool() != (delta > 0))
            applyValue(key, delta > 0);
        return;
    }
    const QList<QJsonValue> options = optionsOf(key, m_collectionIds);
    const int count = int(options.size());
    if (currentKind() == "choice"_L1) {
        const int index = int(options.indexOf(current));
        applyValue(key, options.at(((index + delta) % count + count) % count));
        return;
    }
    // A stepper goes faster while the key is held, and stops at its ends.
    const int stride = autoRepeat ? std::min(1 + m_repeats++ / 4, 5) : 1;
    const int value = current.toInt();
    int below = 0;
    while (below < count && options.at(below).toInt() < value)
        ++below;
    const bool exact = below < count && options.at(below).toInt() == value;
    const int target = std::clamp(
        delta > 0 ? (exact ? below : below - 1) + stride : below - stride, 0, count - 1);
    if (options.at(target).toInt() != value)
        applyValue(key, options.at(target));
}

// The text entry. On the field: OK (Select) opens or closes the on-screen keyboard; Return or
// Enter does too while the text is as it was when the field got the focus, and saves once it has
// changed (a keyboard's Enter, the on-screen keyboard's Enter); Down or Tab goes to the buttons;
// Back or Escape closes the on-screen keyboard first, then leaves without saving. Every other key
// (letters, Left and Right for the caret, Backspace) is the field's. On the buttons: Left/Right
// (Tab) choose, Up (Backtab) returns to the field, OK presses, Back leaves.
bool SettingsController::entryKey(int key)
{
    const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
    const bool back = key == Qt::Key_Escape || key == Qt::Key_Back;
    if (m_entryButton < 0) {
        if (key == Qt::Key_Select || (enter && m_typed == m_baseline))
            showKeyboard(!m_keyboardShown);
        else if (enter)
            save();
        else if (key == Qt::Key_Down || key == Qt::Key_Tab)
            focusEntry(0);
        else if (back && m_keyboardShown)
            showKeyboard(false);
        else if (back)
            leaveEntry();
        else
            return key == Qt::Key_Up;
        return true;
    }
    if (key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Tab)
        focusEntry(std::clamp(
            m_entryButton + (key == Qt::Key_Left ? -1 : 1), 0, int(entryButtons().size()) - 1));
    else if (key == Qt::Key_Up || key == Qt::Key_Backtab)
        focusEntry(-1);
    else if (isOk(key))
        pressEntryButton();
    else if (isBack(key))
        leaveEntry();
    else
        return key == Qt::Key_Down;
    return true;
}

void SettingsController::leaveEntry()
{
    go(m_entryFrom, m_entryFrom == Page::Rows ? 0 : 1);
}

void SettingsController::focusEntry(int button)
{
    // The on-screen keyboard belongs to the field; the field starts over from its text.
    if (button >= 0 && m_keyboardShown)
        showKeyboard(false);
    m_entryButton = button;
    m_baseline = m_typed;
    Q_EMIT focusChanged();
}

void SettingsController::pressEntryButton()
{
    const QString button = entryButtons().at(m_entryButton);
    if (button == "Save"_L1) {
        save();
    } else if (button == "Clear"_L1) {
        // An empty field, to type a new value or to save it empty.
        m_editStart.clear();
        m_typed.clear();
        Q_EMIT fieldReset();
        focusEntry(-1);
    } else {
        leaveEntry();
    }
}

int SettingsController::entryButton() const
{
    return m_entryButton;
}

bool SettingsController::keyboardShown() const
{
    return m_keyboardShown;
}

QRectF SettingsController::keyboardRect() const
{
    return m_keyboardShown ? m_keyboardRect : QRectF();
}

void SettingsController::showKeyboard(bool shown)
{
    if (shown)
        QGuiApplication::inputMethod()->show();
    else
        QGuiApplication::inputMethod()->hide();
    setKeyboardShown(shown);
}

void SettingsController::setKeyboardShown(bool shown)
{
    if (m_keyboardShown == shown)
        return;
    m_keyboardShown = shown;
    Q_EMIT keyboardChanged();
    Q_EMIT focusChanged();
}

void SettingsController::setKeyboardRect(const QRectF &rect)
{
    m_keyboardRect = rect;
    Q_EMIT keyboardChanged();
}

void SettingsController::edited(const QString &text)
{
    if (m_page != Page::Entry)
        return;
    const bool changed = m_typed != m_baseline;
    m_typed = text;
    // OK saves once the text has changed: the hint says so.
    if (changed != (m_typed != m_baseline))
        Q_EMIT focusChanged();
}

void SettingsController::save()
{
    // A refused text stays; OK on it unchanged opens the keyboard again.
    if (!submitText(m_typed))
        m_baseline = m_typed;
    Q_EMIT focusChanged();
}

void SettingsController::activateRow()
{
    const QString key = currentKey();
    const QString kind = currentKind();
    if (key == "auto_update"_L1) {
        setAutoUpdate(m_updates.state() != Updates::State::On);
    } else if (key == "update_now"_L1) {
        updateNow();
    } else if (kind == "switch"_L1) {
        applyValue(key, !m_controller.settings().toJson().value(key).toBool());
    } else if (kind == "list"_L1) {
        go(Page::List, 1);
    } else if (kind == "text"_L1 || kind == "secret"_L1) {
        m_entryFrom = Page::Rows;
        go(Page::Entry);
    } else if (kind == "picker"_L1) {
        openPicker();
    } else if (kind == "scenes"_L1) {
        openScenes();
    } else if (key == "test_connection"_L1) {
        testConnection();
    } else if (key == "preview"_L1) {
        startPreview();
    } else if (key == "forget_immich"_L1) {
        if (m_secrets.immichUrl.isEmpty() && m_secrets.immichApiKey.isEmpty())
            setMessage(u"Immich is not set up"_s);
        else
            ask(key, u"Forget Immich?"_s, u"Forget the server and the key"_s);
    } else if (key == "clear_cache"_L1) {
        ask(key, u"Clear the cache?"_s, u"Delete the downloaded pictures"_s);
    } else if (key == "reset_all"_L1) {
        ask(key, u"Reset every setting?"_s, u"Reset"_s);
    } else {
        openChoices(); // a choice, a stepper or a date
    }
}

// The cursor starts on the value in use.
void SettingsController::openChoices()
{
    const QString key = currentKey();
    const QJsonValue current = m_controller.settings().toJson().value(key);
    int item = 0;
    if (currentKind() == "date"_L1) {
        item = current.isNull() ? 0 : 1;
    } else {
        const QList<QJsonValue> options = optionsOf(key, m_collectionIds);
        item = int(options.indexOf(current)) + 1;
    }
    go(Page::Choices, item);
}

void SettingsController::chooseItem()
{
    const QString key = currentKey();
    if (m_page == Page::Choices) {
        if (m_item == 1 && currentKind() == "date"_L1) {
            m_entryFrom = Page::Choices;
            go(Page::Entry);
            return;
        }
        const QJsonValue value = m_item == 0 ? Settings().toJson().value(key)
                                             : optionsOf(key, m_collectionIds).at(m_item - 1);
        go(Page::Rows);
        applyValue(key, value);
    } else if (m_page == Page::List) {
        chooseListItem();
    } else if (m_page == Page::Picker) {
        toggleMark();
    } else if (m_page == Page::Scenes) {
        m_scene = m_item;
        go(Page::Scene);
    } else if (m_page == Page::Scene) {
        sceneAction();
    } else if (m_item == 0) {
        go(m_confirmFrom, m_confirmItem);
    } else {
        confirmed();
    }
}

void SettingsController::chooseListItem()
{
    const QStringList list = listValues();
    if (m_item == 0) {
        applyValue(currentKey(), Settings().toJson().value(currentKey()));
    } else if (m_item == 1) {
        m_entryFrom = Page::List;
        go(Page::Entry);
    } else if (m_item - 2 < list.size()) {
        ask(u"remove"_s, u"Remove %1?"_s.arg(list.at(m_item - 2)), u"Remove"_s);
    } else {
        ask(u"clear"_s, u"Remove all %1?"_s.arg(labelOf(currentKey()).toLower()), u"Remove all"_s);
    }
}

void SettingsController::toggleMark()
{
    if (m_item == 0) {
        // Back to the default: nothing chosen.
        for (Marked &marked : m_marked)
            marked.selected = false;
        m_unlisted.clear();
        savePicker();
        return;
    }
    Marked &marked = m_marked[m_item - 1];
    if (!marked.selected) {
        qsizetype chosen = m_unlisted.size();
        for (const Marked &other : std::as_const(m_marked))
            chosen += other.selected ? 1 : 0;
        const int limit = findSettingKey(currentKey())->maximum;
        if (chosen >= limit) {
            setMessage(u"At most %1 %2"_s.arg(limit).arg(currentKey()));
            return;
        }
    }
    marked.selected = !marked.selected;
    Q_EMIT itemsChanged();
}

void SettingsController::savePicker()
{
    QStringList ids;
    for (const Marked &marked : std::as_const(m_marked)) {
        if (marked.selected)
            ids.append(marked.id);
    }
    ids.append(m_unlisted);
    m_marked.clear();
    m_unlisted.clear();
    go(Page::Rows);
    apply({ { currentKey(), QJsonArray::fromStringList(ids) } });
}

void SettingsController::ask(const QString &action, const QString &question, const QString &button)
{
    m_confirmAction = action;
    m_confirmQuestion = question;
    m_confirmButton = button;
    m_confirmFrom = m_page;
    m_confirmItem = m_item;
    // Cancel first, and focused.
    go(Page::Confirm, 0);
}

void SettingsController::confirmed()
{
    const QString key = currentKey();
    if (m_confirmAction == "clear_cache"_L1) {
        go(Page::Rows);
        if (m_hooks.clearCache)
            m_hooks.clearCache();
        setMessage(u"The cache is empty"_s);
        Q_EMIT statusChanged();
    } else if (m_confirmAction == "reset_all"_L1) {
        go(Page::Rows);
        if (apply(Settings().toJson()))
            setMessage(u"Every setting is back to its default"_s);
    } else if (m_confirmAction == "remove_offline"_L1) {
        const Scene &scene = *focusedScene();
        go(Page::Scene, 2);
        setMessage(m_hooks.scenery->offline().remove(scene.id)
                ? u"The download of %1 was removed"_s.arg(scene.title)
                : u"The download could not be removed"_s);
    } else if (m_confirmAction == "forget_immich"_L1) {
        go(Page::Rows);
        if (!saveSecrets({ }))
            return;
        if (m_controller.settings().source() == "immich"_L1)
            apply({ { u"source"_s, u"scenic"_s } });
        setMessage(u"Immich was forgotten"_s);
    } else {
        // Removing one entry of a list, or all of them.
        QStringList list = listValues();
        if (m_confirmAction == "remove"_L1)
            list.removeAt(m_confirmItem - 2);
        else
            list.clear();
        // The cursor goes to the entry that took the removed one's place, else the one before.
        go(Page::List, std::min(m_confirmItem, int(list.size()) + 1));
        apply({ { key, QJsonArray::fromStringList(list) } });
    }
}

bool SettingsController::saveSecrets(const Secrets &secrets)
{
    if (!m_store.saveSecrets(secrets)) {
        setMessage(u"The Immich settings could not be saved"_s);
        return false;
    }
    m_secrets = secrets;
    qCInfo(lcSettingsWindow) << "the Immich server or key changed";
    if (m_hooks.applySecrets)
        m_hooks.applySecrets(secrets);
    Q_EMIT rowsChanged();
    Q_EMIT statusChanged();
    return true;
}

bool SettingsController::submitText(const QString &text)
{
    if (m_page != Page::Entry)
        return false;
    const QString key = currentKey();
    const QString kind = currentKind();
    const QString value = text.trimmed();
    if (kind == "date"_L1) {
        if (!applyValue(key, value.isEmpty() ? QJsonValue() : QJsonValue(value)))
            return false;
        go(Page::Rows);
        setMessage(u"Saved"_s);
        return true;
    }
    if (kind == "list"_L1) {
        QStringList list = listValues();
        list.append(value);
        if (!applyValue(key, QJsonArray::fromStringList(list)))
            return false;
        go(Page::List, int(list.size()) + 1);
        setMessage(u"Added "_s + value);
        return true;
    }
    Secrets secrets = m_secrets;
    if (kind == "text"_L1 && value.isEmpty()) {
        secrets.immichUrl.clear();
    } else if (kind == "text"_L1) {
        QString problem;
        const QUrl url = normaliseServerUrl(text, &problem);
        if (url.isEmpty()) {
            setMessage(problem);
            return false;
        }
        secrets.immichUrl = url.toString();
    } else if (value.size() > 512 || value.contains(u' ')) {
        setMessage(u"That is not an API key"_s);
        return false;
    } else {
        secrets.immichApiKey = value;
    }
    if (!saveSecrets(secrets))
        return false;
    go(Page::Rows);
    setMessage(u"Saved"_s);
    return true;
}

void SettingsController::testConnection()
{
    if (!m_immich.configured()) {
        setMessage(connectionMessage(ImmichResult::NotConfigured, { }));
        return;
    }
    setBusy(true);
    setMessage(u"Testing…"_s);
    ImmichFilters any;
    any.media = u"both"_s;
    m_immich.search(any, 1, [this](ImmichResult searched, const QList<MediaItem> &) {
        if (searched != ImmichResult::Ok) {
            setBusy(false);
            setMessage(connectionMessage(searched, u"asset.read"_s));
            return;
        }
        m_immich.albums([this](ImmichResult listed, const QList<NamedId> &albums) {
            if (listed != ImmichResult::Ok) {
                setBusy(false);
                setMessage(connectionMessage(listed, u"album.read"_s));
                return;
            }
            const qsizetype albumCount = albums.size();
            m_immich.people([this, albumCount](ImmichResult found, const QList<NamedId> &people) {
                setBusy(false);
                setMessage(found != ImmichResult::Ok
                        ? connectionMessage(found, u"person.read"_s)
                        : u"Connected: %1 albums, %2 people"_s.arg(albumCount).arg(people.size()));
            });
        });
    });
}

// The `start` command, as the remote or Home Assistant would send it; only the lock refuses it.
void SettingsController::startPreview()
{
    const QJsonObject request { { u"id"_s, u"settings-"_s + QUuid::createUuid().toString() },
        { u"command"_s, u"start"_s }, { u"reason"_s, u"settings_preview"_s } };
    const QJsonObject reply = QJsonDocument::fromJson(
        m_controller.execute(QJsonDocument(request).toJson(QJsonDocument::Compact)))
                                  .object();
    if (!reply.value("ok"_L1).toBool()) {
        setMessage(u"Ambient cannot start: %1"_s.arg(
            reply.value("error"_L1).toObject().value("message"_L1).toString()));
        return;
    }
    Q_EMIT previewStarted();
}

void SettingsController::setAutoUpdate(bool on)
{
    const Updates::State state = m_updates.state();
    if (state != Updates::State::On && state != Updates::State::Off) {
        setMessage(u"The nightly update is not installed here"_s);
        return;
    }
    const QPointer<SettingsController> self(this);
    m_updates.setEnabled(on, [self, on](bool ok) {
        if (self) {
            self->setMessage(!ok ? u"%1 refused the change"_s.arg(self->m_updates.manager())
                    : on         ? u"The nightly update is on"_s
                                 : u"The nightly update is off"_s);
        }
    });
}

void SettingsController::updateNow()
{
    const Updates::State state = m_updates.state();
    if (state != Updates::State::On && state != Updates::State::Off) {
        setMessage(u"The nightly update is not installed here"_s);
        return;
    }
    const QString waiting = m_updates.waiting();
    const QString started = waiting.isEmpty()
        ? u"Looking for a newer release; Ambient restarts if one is installed"_s
        : u"Switching to %1; Ambient restarts"_s.arg(waiting);
    const QPointer<SettingsController> self(this);
    m_updates.updateNow([self, started](bool ok) {
        if (self)
            self->setMessage(
                ok ? started : u"%1 refused the update"_s.arg(self->m_updates.manager()));
    });
}

void SettingsController::openPicker()
{
    if (!m_immich.configured()) {
        setMessage(connectionMessage(ImmichResult::NotConfigured, { }));
        return;
    }
    setBusy(true);
    setMessage(u"Asking the server…"_s);
    const QString key = currentKey();
    const auto show = [this, key](ImmichResult result, const QList<NamedId> &listed) {
        setBusy(false);
        if (result != ImmichResult::Ok) {
            setMessage(connectionMessage(result, permissionOf(key)));
            return;
        }
        // The cursor moved on while the server answered: nothing opens.
        if (m_page != Page::Rows || currentKey() != key) {
            setMessage(QString());
            return;
        }
        const QStringList chosen
            = m_controller.settings().toJson().value(key).toVariant().toStringList();
        m_marked.clear();
        m_unlisted = chosen;
        for (const NamedId &named : listed) {
            m_marked.append({ named.id, named.name, chosen.contains(named.id) });
            m_unlisted.removeAll(named.id);
        }
        go(Page::Picker, listed.isEmpty() ? 0 : 1);
    };
    if (key == "albums"_L1)
        m_immich.albums(show);
    else if (key == "people"_L1)
        m_immich.people(show);
    else
        m_immich.tags(show);
}

QUrl SettingsController::watchSource() const
{
    return m_watch;
}

const Scene *SettingsController::focusedScene() const
{
    return &m_hooks.scenery->catalogue().scenes.at(m_scene);
}

// The line under a scenery page's title.
QString SettingsController::sceneText() const
{
    if (m_page == Page::Scenes) {
        const OfflineStore &offline = m_hooks.scenery->offline();
        QString text = u"Footage from Wikimedia Commons, streamed while it shows: nothing is kept "
                       "unless you download it."_s;
        if (!offline.scenes().isEmpty()) {
            text += u" Downloaded: %1 (%2, apart from the space for pictures)."_s
                        .arg(offline.scenes().size())
                        .arg(byteSize(offline.totalBytes()));
        }
        return text;
    }
    const Scene &scene = *focusedScene();
    return scene.place + u" · "_s + sceneDetails(scene) + u" · "_s + scene.attribution();
}

// "39 s, 1080p, 12 MB": the copy that plays here.
QString SettingsController::sceneDetails(const Scene &scene) const
{
    const std::optional<Rendition> copy = m_hooks.scenery->rendition(scene);
    const QString length = duration(int(std::lround(scene.duration)));
    if (!copy)
        return length + u", no copy plays here"_s;
    return u"%1, %2p, %3"_s.arg(length).arg(copy->size.height()).arg(byteSize(copy->bytes));
}

QVariantList SettingsController::scenes() const
{
    QVariantList scenes;
    if (!m_hooks.scenery)
        return scenes;
    const OfflineStore &offline = m_hooks.scenery->offline();
    const Scene *inUse
        = m_controller.settings().scenery() == "motion"_L1 ? m_hooks.scenery->scene() : nullptr;
    for (const Scene &scene : m_hooks.scenery->catalogue().scenes) {
        QString state;
        if (offline.contains(scene.id))
            state = u"Downloaded"_s;
        else if (offline.downloading() == scene.id)
            state = u"Downloading %1 %"_s.arg(offline.received() * 100 / offline.expected());
        const bool thumbnail = m_hooks.thumbnails && m_hooks.thumbnails->has(scene.id);
        const bool chosen = inUse == &scene;
        QString line = scene.place + u" · "_s + sceneDetails(scene);
        if (!state.isEmpty())
            line += u" · "_s + state;
        scenes.append(QVariantMap { { u"id"_s, scene.id },
            { u"label"_s, chosen ? scene.title + u"  (in use)"_s : scene.title },
            { u"line"_s, line }, { u"attribution"_s, scene.attribution() },
            { u"thumbnail"_s, u"image://scenery/%1?%2"_s.arg(scene.id).arg(thumbnail ? 1 : 0) },
            { u"chosen"_s, chosen } });
    }
    return scenes;
}

// Preview, use, and the offline copy: download it (with its size), cancel it, or remove it.
QVariantList SettingsController::sceneActions() const
{
    const Scene &scene = *focusedScene();
    const OfflineStore &offline = m_hooks.scenery->offline();
    const bool chosen
        = m_controller.settings().scenery() == "motion"_L1 && m_hooks.scenery->scene() == &scene;
    QVariantList actions { entry(u"Preview"_s),
        entry(chosen ? u"In use"_s : u"Use this scene"_s, chosen) };
    if (offline.contains(scene.id)) {
        actions.append(entry(
            u"Remove download (%1)"_s.arg(byteSize(offline.entry(scene.id).bytes)), false, true));
    } else if (offline.downloading() == scene.id) {
        actions.append(entry(u"Cancel download (%1 of %2)"_s.arg(
            byteSize(offline.received()), byteSize(offline.expected()))));
    } else {
        const std::optional<Rendition> copy = chooseRendition(
            scene, m_hooks.scenery->screenPixels(), m_hooks.scenery->guard().maxHeight());
        actions.append(entry(copy ? u"Download for offline use (%1)"_s.arg(byteSize(copy->bytes))
                                  : u"Download for offline use (no copy plays here)"_s));
    }
    return actions;
}

void SettingsController::openScenes()
{
    if (!m_hooks.scenery || m_hooks.scenery->catalogue().scenes.isEmpty()) {
        setMessage(u"Motion scenery is not available"_s);
        return;
    }
    if (m_hooks.thumbnails)
        m_hooks.thumbnails->fetch();
    const Scene *inUse = m_hooks.scenery->scene();
    go(Page::Scenes, int(inUse - m_hooks.scenery->catalogue().scenes.constData()));
}

void SettingsController::sceneAction()
{
    const Scene &scene = *focusedScene();
    OfflineStore &offline = m_hooks.scenery->offline();
    if (m_item == 0) {
        startWatch();
    } else if (m_item == 1) {
        chooseScene();
    } else if (offline.contains(scene.id)) {
        ask(u"remove_offline"_s, u"Remove the download of %1?"_s.arg(scene.title),
            u"Remove the download"_s);
    } else if (offline.downloading() == scene.id) {
        offline.cancel();
        setMessage(u"The download was cancelled"_s);
    } else {
        const std::optional<Rendition> copy = chooseRendition(
            scene, m_hooks.scenery->screenPixels(), m_hooks.scenery->guard().maxHeight());
        QString problem = u"No copy of this scene plays here"_s;
        if (copy && offline.download(scene.id, *copy, &problem))
            setMessage(u"Downloading %1 (%2)"_s.arg(scene.title, byteSize(copy->bytes)));
        else
            setMessage(problem);
    }
}

// The focused scene becomes the footage, and motion scenery is turned on.
void SettingsController::chooseScene()
{
    const Scene &scene = *focusedScene();
    if (m_page == Page::Watch)
        go(Page::Scenes, m_scene);
    if (apply({ { u"scenery"_s, u"motion"_s }, { u"scene"_s, scene.id } }))
        setMessage(u"Moving footage: %1"_s.arg(scene.title));
}

// Plays the focused scene in the window: its offline copy, or a stream through memory.
void SettingsController::startWatch()
{
    const Scene &scene = *focusedScene();
    MotionScenery &scenery = *m_hooks.scenery;
    const std::optional<Rendition> copy = scenery.rendition(scene);
    if (!copy) {
        setMessage(u"No copy of this scene plays here"_s);
        return;
    }
    const bool local = scenery.offline().contains(scene.id)
        && scenery.offline().entry(scene.id).url == copy->url;
    const QUrl source = local ? QUrl::fromLocalFile(scenery.offline().filePath(scene.id))
                              : scenery.relay().open(copy->url, copy->bytes);
    if (source.isEmpty()) {
        setMessage(u"The footage cannot be streamed"_s);
        return;
    }
    go(Page::Watch);
    m_watch = source;
    m_watchStreamed = !local;
    Q_EMIT focusChanged();
    setMessage(local ? u"Playing the offline copy"_s
                     : u"Streaming; nothing is kept unless you download it"_s);
}

void SettingsController::stopWatch()
{
    if (m_watchStreamed)
        m_hooks.scenery->relay().close(m_watch);
    m_watch.clear();
    m_watchStreamed = false;
}

void SettingsController::watchFailed()
{
    if (m_page != Page::Watch)
        return;
    go(Page::Scenes, m_scene);
    setMessage(u"The preview cannot play: the network, or this television's decoder"_s);
}

} // namespace ambient
