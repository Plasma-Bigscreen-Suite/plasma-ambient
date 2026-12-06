#include "settingscontroller.h"

#include "controller.h"
#include "immich.h"
#include "immichclient.h"
#include "motion.h"
#include "scenic.h"
#include "settings.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QUuid>

#include <algorithm>
#include <array>

Q_LOGGING_CATEGORY(lcSettingsWindow, "ambient.settings")

namespace ambient {

namespace {

using namespace Qt::StringLiterals;

const auto kReset = u"__reset"_s;
const auto kEdit = u"__edit"_s;
const auto kCancel = u"__cancel"_s;
const auto kConfirm = u"confirm"_s;

struct SectionSpec {
    const char *label;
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
    const char *help;
};

// Every row, section by section. A setting's key is its key in the settings file.
constexpr std::array kRows {
    RowSpec { "preview", "Preview now", "action", 0,
        "Starts Ambient now; any key ends it and comes back here" },
    RowSpec { "enabled", "Start when idle", "toggle", 0,
        "Off: Ambient starts only when asked (Preview, a command, Home Assistant)" },
    RowSpec { "idle_timeout", "Start after", "number", 0,
        "How long without a key press before Ambient starts" },
    RowSpec { "idle_source", "Keep-awake requests", "choice", 0,
        "Whether an application asking the screen to stay on keeps Ambient away" },
    RowSpec { "paused_video_timeout", "Paused video waits", "number", 0,
        "How long a paused video keeps Ambient away" },
    RowSpec { "source", "Pictures from", "choice", 1,
        "Scenic pictures from Wikimedia Commons and NASA, or your own Immich photos" },
    RowSpec { "collection", "Collection", "choice", 1, "Which scenic pictures to show" },
    RowSpec { "style", "Motion style", "choice", 1, "How each picture moves while it shows" },
    RowSpec {
        "interval", "Each picture for", "number", 1, "How long one picture stays before the next" },
    RowSpec { "show_clock", "Clock", "toggle", 2, "Shows the time in a corner" },
    RowSpec { "show_date", "Date", "toggle", 2, "Shows the date under the clock" },
    RowSpec { "show_music", "Playing song", "toggle", 2,
        "Shows the song that is playing, with its cover" },
    RowSpec { "motion", "Movement", "choice", 2,
        "Less movement in Ambient and in this window; None keeps everything still" },
    RowSpec { "overscan", "Edge margin", "number", 2,
        "Keeps text clear of the screen's edges; this window follows it" },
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
        "favorites", "Favourites only", "toggle", 3, "Only photos marked as favourite in Immich" },
    RowSpec { "taken_after", "Taken after", "date", 3, "Only photos taken on or after this date" },
    RowSpec {
        "taken_before", "Taken before", "date", 3, "Only photos taken on or before this date" },
    RowSpec { "media", "Show", "choice", 3, "Photos, videos, or both" },
    RowSpec { "expose_photo_details", "Share photo details", "toggle", 3,
        "Lets Home Assistant read the title and place of the photo on screen" },
    RowSpec { "forget_immich", "Forget Immich", "action", 3,
        "Deletes the server address and the key from this television" },
    RowSpec { "cache_limit_mb", "Space for pictures", "number", 4,
        "The most disk space downloaded pictures may take" },
    RowSpec { "music_players", "Music players", "names", 4,
        "Players whose playback does not keep Ambient away (MPRIS names)" },
    RowSpec { "ignored_inhibitors", "Ignored keep-awake apps", "names", 4,
        "Applications whose keep-awake requests are ignored" },
    RowSpec { "clear_cache", "Clear cache", "action", 4,
        "Deletes the downloaded pictures; new ones are fetched while Ambient runs" },
    RowSpec { "reset_all", "Reset all settings", "action", 4,
        "Every setting back to its default; the Immich server and key stay" },
};

// What a confirmation asks and what its OK item says.
struct ConfirmSpec {
    const char *action;
    const char *question;
    const char *confirm;
};

constexpr std::array kConfirmations {
    ConfirmSpec { "forget_immich", "Forget Immich?", "Forget the server and the key" },
    ConfirmSpec { "clear_cache", "Clear the cache?", "Delete the downloaded pictures" },
    ConfirmSpec { "reset_all", "Reset all settings?", "Reset every setting" },
};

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
    const RowSpec *spec = findRow(key);
    return spec ? QString::fromLatin1(spec->kind) : QString();
}

QString labelOf(const QString &key)
{
    const RowSpec *spec = findRow(key);
    return spec ? QString::fromLatin1(spec->label) : QString();
}

const ConfirmSpec &confirmationOf(const QString &action)
{
    return *std::find_if(kConfirmations.begin(), kConfirmations.end(),
        [&action](const ConfirmSpec &spec) { return action == QLatin1String(spec.action); });
}

const QHash<QString, QString> &choiceLabels()
{
    static const QHash<QString, QString> labels {
        { u"source/scenic"_s, u"Scenic collections"_s },
        { u"source/immich"_s, u"Immich"_s },
        { u"style/kenburns"_s, u"Ken Burns"_s },
        { u"style/pan"_s, u"Pan"_s },
        { u"style/crossfade"_s, u"Cross-fade"_s },
        { u"style/still"_s, u"Still"_s },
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
    };
    return labels;
}

QList<int> presets(const QString &key)
{
    if (key == "interval"_L1)
        return { 5, 10, 15, 20, 30, 45, 60, 90, 120, 180, 300, 600, 900, 1800, 3600 };
    if (key == "idle_timeout"_L1)
        return { 30, 60, 120, 180, 300, 600, 900, 1200, 1800, 2700, 3600, 7200, 14400, 28800,
            86400 };
    if (key == "paused_video_timeout"_L1)
        return { 0, 30, 60, 120, 300, 600, 900, 1800, 3600, 7200, 14400, 43200, 86400 };
    if (key == "overscan"_L1)
        return { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
    return { 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536 };
}

QStringList choicesOf(const QString &key, const QStringList &collections)
{
    return key == "collection"_L1 ? collections
                                  : QString::fromLatin1(findSettingKey(key)->choices).split(u'|');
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

QString permissionOf(const QString &picker)
{
    if (picker == "albums"_L1)
        return u"album.read"_s;
    return picker == "people"_L1 ? u"person.read"_s : u"tag.read"_s;
}

QVariantMap hint(const QString &key, const QString &action)
{
    return { { u"key"_s, key }, { u"action"_s, action } };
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

SettingsController::SettingsController(Controller &controller, SettingsStore &store,
    ImmichClient &immich, SettingsHooks hooks, QObject *parent)
    : QObject(parent), m_controller(controller), m_store(store), m_immich(immich),
      m_hooks(std::move(hooks)), m_secrets(m_store.loadSecrets())
{
    for (const Collection &collection : scenicCollections()) {
        m_collectionIds.append(collection.id);
        m_collectionNames.append(collection.name);
    }
    connect(&m_controller, &Controller::settingsChanged, this, &SettingsController::rowsChanged);
    connect(&m_controller, &Controller::stateChanged, this, &SettingsController::rowsChanged);
    connect(&m_immich, &ImmichClient::connectedChanged, this, &SettingsController::rowsChanged);
}

QVariantList SettingsController::sections() const
{
    QVariantList sections;
    for (const SectionSpec &spec : kSections) {
        // The theme's icon, or the label's first letter when the theme has none.
        const QString label = QString::fromLatin1(spec.label);
        sections.append(QVariantMap { { u"label"_s, label },
            { u"iconSource"_s,
                u"image://themeicon/%1/%2"_s.arg(
                    QString::fromLatin1(spec.icon), label.left(1)) } });
    }
    return sections;
}

QString SettingsController::keyAt(int row) const
{
    int index = 0;
    for (const RowSpec &spec : kRows) {
        if (spec.section == m_section && index++ == row)
            return QString::fromLatin1(spec.key);
    }
    return { };
}

int SettingsController::locate(const QString &key)
{
    const RowSpec *spec = findRow(key);
    if (!spec)
        return -1;
    selectSection(spec->section);
    int index = 0;
    while (keyAt(index) != key)
        ++index;
    return index;
}

// How a setting's value reads, in a row and on its page.
QString SettingsController::valueText(const QString &key, const QJsonValue &value) const
{
    const QString kind = kindOf(key);
    if (kind == "toggle"_L1)
        return value.toBool() ? u"On"_s : u"Off"_s;
    if (key == "collection"_L1)
        return m_collectionNames.value(m_collectionIds.indexOf(value.toString()));
    if (kind == "choice"_L1)
        return choiceLabels().value(key + u'/' + value.toString());
    if (key == "cache_limit_mb"_L1)
        return size(value.toInt());
    if (key == "overscan"_L1)
        return u"%1 %"_s.arg(value.toInt());
    if (key == "paused_video_timeout"_L1 && value.toInt() == 0)
        return u"Not at all"_s;
    if (kind == "number"_L1)
        return duration(value.toInt());
    if (kind == "date"_L1)
        return value.isNull() ? u"Any date"_s : value.toString();
    const qsizetype count = value.toArray().size();
    if (kind == "names"_L1)
        return count == 0 ? u"None"_s : u"%1 names"_s.arg(count);
    // A picker.
    if (count > 0)
        return u"%1 chosen"_s.arg(count);
    return key == "albums"_L1 ? u"All"_s : key == "people"_L1 ? u"Anyone"_s : u"Any"_s;
}

QVariantList SettingsController::rows() const
{
    const QJsonObject values = m_controller.settings().toJson();
    const QJsonObject defaults = Settings().toJson();
    QVariantList rows;
    for (const RowSpec &spec : kRows) {
        if (spec.section != m_section)
            continue;
        const QString key = QString::fromLatin1(spec.key);
        const QString kind = QString::fromLatin1(spec.kind);
        QString value;
        QString help = QString::fromLatin1(spec.help);
        if (values.contains(key)) {
            value = valueText(key, values.value(key));
            help += u" (default: %1)"_s.arg(valueText(key, defaults.value(key)));
        } else if (key == "immich_server"_L1) {
            value = m_secrets.immichUrl.isEmpty() ? u"Not set"_s : m_secrets.immichUrl;
        } else if (key == "immich_key"_L1) {
            // Only whether there is one; never any of it.
            value = m_secrets.immichApiKey.isEmpty() ? u"Not set"_s : u"Saved"_s;
        }
        rows.append(
            QVariantMap { { u"key"_s, key }, { u"label"_s, QString::fromLatin1(spec.label) },
                { u"value"_s, value }, { u"kind"_s, kind }, { u"help"_s, help },
                { u"adjustable"_s,
                    kind == "toggle"_L1 || kind == "choice"_L1 || kind == "number"_L1 } });
    }
    return rows;
}

QVariantList SettingsController::status() const
{
    const auto cell = [](const QString &label, const QString &value) {
        return QVariantMap { { u"label"_s, label }, { u"value"_s, value } };
    };
    return {
        cell(u"Version"_s, m_controller.version()),
        cell(u"Ambient"_s,
            m_controller.session() == Session::None ? u"Running"_s : u"Showing pictures"_s),
        cell(u"Home Assistant bridge"_s, m_bridgePresent ? u"Running"_s : u"Not running"_s),
        cell(u"Immich"_s,
            !m_immich.configured()     ? u"Not set up"_s
                : m_immich.connected() ? u"Connected"_s
                                       : u"Not connected yet"_s),
        cell(u"Pictures kept"_s,
            u"%1 of %2"_s.arg(
                size(m_hooks.cacheBytes() >> 20), size(m_controller.settings().cacheLimitMb()))),
    };
}

QString SettingsController::area() const
{
    switch (m_area) {
    case Area::Sections:
        return u"sections"_s;
    case Area::Rows:
        return u"rows"_s;
    case Area::Page:
        return u"page"_s;
    case Area::Edit:
        break;
    }
    return u"edit"_s;
}

QString SettingsController::title() const
{
    if (m_area == Area::Edit)
        return labelOf(m_editing);
    if (m_area != Area::Page)
        return u"Ambient Settings"_s;
    return m_picker == kConfirm ? QString::fromLatin1(confirmationOf(m_action).question)
                                : labelOf(m_picker);
}

QVariantList SettingsController::hints() const
{
    const QString back = u"Back"_s;
    if (m_area == Area::Sections)
        return { hint(u"▲ ▼"_s, u"Move"_s), hint(u"OK"_s, u"Open"_s), hint(back, u"Close"_s) };
    if (m_area == Area::Edit)
        return { hint(u"OK"_s, u"Save"_s), hint(back, u"Cancel"_s) };
    if (m_area == Area::Page) {
        if (m_multi)
            return { hint(u"▲ ▼"_s, u"Move"_s), hint(u"OK"_s, u"Mark"_s),
                hint(back, u"Save and return"_s) };
        return { hint(u"▲ ▼"_s, u"Move"_s), hint(u"OK"_s, u"Choose"_s), hint(back, u"Cancel"_s) };
    }
    const QString kind = kindOf(keyAt(m_row));
    const QVariantMap up = hint(back, u"Sections"_s);
    if (kind == "toggle"_L1)
        return { hint(u"◀ ▶"_s, u"Change"_s), hint(u"OK"_s, u"Switch"_s), up };
    if (kind == "choice"_L1 || kind == "number"_L1)
        return { hint(u"◀ ▶"_s, u"Change"_s), hint(u"OK"_s, u"All choices"_s), up };
    if (kind == "action"_L1)
        return { hint(u"OK"_s, labelOf(keyAt(m_row))), up };
    if (kind == "picker"_L1)
        return { hint(u"OK"_s, u"Choose"_s), up };
    return { hint(u"OK"_s, u"Change"_s), up };
}

QString SettingsController::pageHelp() const
{
    if (m_area == Area::Page && m_picker == kConfirm)
        return QString::fromLatin1(findRow(m_action)->help);
    const QString open = m_area == Area::Edit ? m_editing : m_picker;
    const RowSpec *spec = findRow(open);
    return spec ? QString::fromLatin1(spec->help) : QString();
}

QString SettingsController::editing() const
{
    return m_editing;
}

QString SettingsController::editText() const
{
    if (m_editing == "immich_server"_L1)
        return m_secrets.immichUrl;
    const QString kind = kindOf(m_editing);
    const QJsonValue value = m_controller.settings().toJson().value(m_editing);
    if (kind == "date"_L1)
        return value.toString();
    if (kind == "names"_L1) {
        QStringList names;
        for (const QJsonValue &name : value.toArray())
            names.append(name.toString());
        return names.join(u", "_s);
    }
    return { }; // the key, or nothing edited
}

int SettingsController::editHints() const
{
    const QString kind = kindOf(m_editing);
    Qt::InputMethodHints hints = Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText;
    if (kind == "text"_L1)
        hints |= Qt::ImhUrlCharactersOnly;
    else if (kind == "secret"_L1)
        hints |= Qt::ImhHiddenText | Qt::ImhSensitiveData;
    else if (kind == "date"_L1)
        hints |= Qt::ImhPreferNumbers;
    else if (kind == "names"_L1)
        hints |= Qt::ImhPreferLowercase;
    return int(hints);
}

QString SettingsController::editPlaceholder() const
{
    const QString kind = kindOf(m_editing);
    if (kind == "text"_L1)
        return u"https://photos.example.org"_s;
    if (kind == "secret"_L1)
        return u"API key"_s;
    if (kind == "date"_L1)
        return u"2024-06-30, or empty for any date"_s;
    return kind == "names"_L1 ? u"Names separated by commas"_s : QString();
}

QVariantList SettingsController::pickerItems() const
{
    QVariantList items;
    for (const PickerItem &item : m_items) {
        items.append(QVariantMap {
            { u"id"_s, item.id }, { u"name"_s, item.name }, { u"selected"_s, item.selected } });
    }
    return items;
}

int SettingsController::pickerIndex() const
{
    if (m_multi)
        return 0;
    for (qsizetype i = 0; i < m_items.size(); ++i) {
        if (m_items[i].selected)
            return int(i);
    }
    return 0; // also "Cancel" on a confirmation
}

double SettingsController::safeArea() const
{
    return m_controller.settings().overscan() / 100.0;
}

int SettingsController::moveDuration() const
{
    return parseMotion(m_controller.settings().motion()) == Motion::Full ? 150 : 0;
}

void SettingsController::setBridgePresent(bool present)
{
    m_bridgePresent = present;
    Q_EMIT rowsChanged();
}

void SettingsController::selectSection(int section)
{
    if (section < 0 || section >= int(kSections.size()) || section == m_section)
        return;
    m_section = section;
    m_row = 0;
    Q_EMIT sectionChanged();
    Q_EMIT rowsChanged();
    Q_EMIT hintsChanged();
}

void SettingsController::setRow(int row)
{
    m_row = row;
    m_repeats = 0;
    Q_EMIT hintsChanged();
}

void SettingsController::enterRows()
{
    setArea(Area::Rows);
}

void SettingsController::setArea(Area area)
{
    m_area = area;
    Q_EMIT areaChanged();
    Q_EMIT hintsChanged();
}

void SettingsController::setMessage(const QString &message)
{
    m_message = message;
    Q_EMIT messageChanged();
}

void SettingsController::setBusy(bool busy)
{
    m_busy = busy;
    Q_EMIT busyChanged();
}

void SettingsController::setEditing(const QString &key)
{
    m_editing = key;
    setArea(key.isEmpty() ? Area::Rows : Area::Edit);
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
    Q_EMIT rowsChanged();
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

void SettingsController::step(int row, int delta, bool autoRepeat)
{
    const QString key = keyAt(row);
    const QString kind = kindOf(key);
    const QJsonObject values = m_controller.settings().toJson();
    m_repeats = autoRepeat ? m_repeats + 1 : 0;
    if (kind == "toggle"_L1) {
        applyValue(key, !values.value(key).toBool());
    } else if (kind == "choice"_L1) {
        const QStringList choices = choicesOf(key, m_collectionIds);
        const qsizetype count = choices.size();
        const qsizetype index = choices.indexOf(values.value(key).toString());
        applyValue(key, choices.at(((index + delta) % count + count) % count));
    } else if (kind == "number"_L1) {
        // Held down, the value moves one more preset for every five repeats.
        const int stride = 1 + m_repeats / 5;
        const int current = values.value(key).toInt();
        const QList<int> steps = presets(key);
        qsizetype index = delta > 0
            ? std::upper_bound(steps.begin(), steps.end(), current) - steps.begin() - 1 + stride
            : std::lower_bound(steps.begin(), steps.end(), current) - steps.begin() - stride;
        index = std::clamp<qsizetype>(index, 0, steps.size() - 1);
        if (steps.at(index) != current)
            applyValue(key, steps.at(index));
    } else if (delta < 0) {
        setArea(Area::Sections); // nothing to change: Left goes back to the sections
    }
}

void SettingsController::activate(int row)
{
    const QString key = keyAt(row);
    const QString kind = kindOf(key);
    if (kind == "toggle"_L1)
        step(row, 1);
    else if (kind == "text"_L1 || kind == "secret"_L1)
        setEditing(key);
    else if (kind == "action"_L1)
        runAction(key);
    else if (kind == "picker"_L1)
        openPicker(key);
    else if (!kind.isEmpty())
        openOptions(key);
}

void SettingsController::runAction(const QString &key)
{
    if (key == "test_connection"_L1) {
        testConnection();
    } else if (key == "preview"_L1) {
        preview();
    } else if (key == "forget_immich"_L1 && m_secrets.immichUrl.isEmpty()
        && m_secrets.immichApiKey.isEmpty()) {
        setMessage(u"Immich is not set up"_s);
    } else {
        // A destructive action: a confirmation whose cursor starts on Cancel.
        m_action = key;
        showPage(kConfirm, false,
            { { kCancel, u"Cancel"_s, false },
                { key, QString::fromLatin1(confirmationOf(key).confirm), false } });
    }
}

void SettingsController::confirmed(const QString &action)
{
    if (action == "clear_cache"_L1) {
        if (m_hooks.clearCache)
            m_hooks.clearCache();
        setMessage(u"The cache is empty"_s);
        Q_EMIT rowsChanged();
    } else if (action == "reset_all"_L1) {
        if (apply(Settings().toJson()))
            setMessage(u"Every setting is back to its default"_s);
    } else if (saveSecrets({ })) {
        if (m_controller.settings().source() == "immich"_L1)
            apply({ { u"source"_s, u"scenic"_s } });
        setMessage(u"Immich was forgotten"_s);
    }
}

// A page with every value of a setting and "Reset to default"; a date or a list of names offers
// "Change…" instead of values.
void SettingsController::openOptions(const QString &key)
{
    const QString kind = kindOf(key);
    const QJsonValue current = m_controller.settings().toJson().value(key);
    const QJsonValue standard = Settings().toJson().value(key);
    QList<PickerItem> items;
    if (kind == "number"_L1) {
        for (const int value : presets(key))
            items.append({ QString::number(value), valueText(key, value), current == value });
    } else if (kind == "choice"_L1) {
        for (const QString &choice : choicesOf(key, m_collectionIds))
            items.append({ choice, valueText(key, choice), current == choice });
    } else {
        items.append({ kEdit, u"Change…"_s, false });
    }
    items.append({ kReset, u"Reset to default (%1)"_s.arg(valueText(key, standard)), false });
    showPage(key, false, items);
}

void SettingsController::showPage(const QString &key, bool multi, const QList<PickerItem> &items)
{
    m_items = items;
    m_multi = multi;
    m_picker = key;
    Q_EMIT pickerChanged();
    setArea(Area::Page);
}

void SettingsController::closePage()
{
    m_picker.clear();
    m_items.clear();
    m_unlisted.clear();
    m_multi = false;
    Q_EMIT pickerChanged();
    setArea(Area::Rows);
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
    return true;
}

bool SettingsController::submitText(const QString &text)
{
    const QString kind = kindOf(m_editing);
    if (kind == "date"_L1) {
        const QString date = text.trimmed();
        if (!applyValue(m_editing, date.isEmpty() ? QJsonValue() : QJsonValue(date)))
            return false;
    } else if (kind == "names"_L1) {
        QJsonArray names;
        for (const QString &name : text.split(u',')) {
            if (!name.trimmed().isEmpty())
                names.append(name.trimmed());
        }
        if (!applyValue(m_editing, names))
            return false;
    } else if (kind == "text"_L1 || kind == "secret"_L1) {
        Secrets secrets = m_secrets;
        if (kind == "text"_L1) {
            if (text.trimmed().isEmpty()) {
                secrets.immichUrl.clear();
            } else {
                QString problem;
                const QUrl url = normaliseServerUrl(text, &problem);
                if (url.isEmpty()) {
                    setMessage(problem);
                    return false;
                }
                secrets.immichUrl = url.toString();
            }
        } else {
            const QString key = text.trimmed();
            if (key.size() > 512 || key.contains(u' ')) {
                setMessage(u"That is not an API key"_s);
                return false;
            }
            secrets.immichApiKey = key;
        }
        if (!saveSecrets(secrets))
            return false;
    } else {
        return false;
    }
    setEditing(QString());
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
void SettingsController::preview()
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
    setMessage(QString());
    Q_EMIT previewStarted();
}

void SettingsController::openPicker(const QString &key)
{
    if (!m_immich.configured()) {
        setMessage(connectionMessage(ImmichResult::NotConfigured, { }));
        return;
    }
    setBusy(true);
    const auto show = [this, key](ImmichResult result, const QList<NamedId> &listed) {
        setBusy(false);
        if (result != ImmichResult::Ok) {
            setMessage(connectionMessage(result, permissionOf(key)));
            return;
        }
        const QStringList chosen
            = m_controller.settings().toJson().value(key).toVariant().toStringList();
        QList<PickerItem> items;
        QStringList unlisted = chosen;
        for (const NamedId &entry : listed) {
            items.append({ entry.id, entry.name, chosen.contains(entry.id) });
            unlisted.removeAll(entry.id);
        }
        items.append(
            { kReset, u"Reset to default (%1)"_s.arg(valueText(key, QJsonArray())), false });
        setMessage(QString());
        m_unlisted = unlisted;
        showPage(key, true, items);
    };
    if (key == "albums"_L1)
        m_immich.albums(show);
    else if (key == "people"_L1)
        m_immich.people(show);
    else
        m_immich.tags(show);
}

void SettingsController::togglePicked(int index)
{
    if (m_picker.isEmpty() || index < 0 || index >= m_items.size())
        return;
    const QString key = m_picker;
    const QString id = m_items[index].id;
    if (key == kConfirm) {
        closePage();
        if (id != kCancel)
            confirmed(id);
        return;
    }
    if (id == kReset) {
        closePage();
        if (applyValue(key, Settings().toJson().value(key)))
            setMessage(u"%1: back to the default"_s.arg(labelOf(key)));
        return;
    }
    if (id == kEdit) {
        closePage();
        setEditing(key);
        return;
    }
    if (!m_multi) {
        closePage();
        applyValue(key, kindOf(key) == "number"_L1 ? QJsonValue(id.toInt()) : QJsonValue(id));
        return;
    }
    PickerItem &item = m_items[index];
    if (!item.selected) {
        qsizetype chosen = m_unlisted.size();
        for (const PickerItem &other : std::as_const(m_items))
            chosen += other.selected ? 1 : 0;
        const int limit = findSettingKey(key)->maximum;
        if (chosen >= limit) {
            setMessage(u"At most %1 %2"_s.arg(limit).arg(key));
            return;
        }
    }
    item.selected = !item.selected;
    Q_EMIT pickerChanged();
}

void SettingsController::back()
{
    if (m_area == Area::Edit) {
        setEditing(QString());
    } else if (m_area == Area::Page) {
        const QString key = m_picker;
        const bool multi = m_multi;
        QStringList ids;
        for (const PickerItem &item : std::as_const(m_items)) {
            if (item.selected)
                ids.append(item.id);
        }
        ids.append(m_unlisted);
        closePage();
        if (multi)
            apply({ { key, QJsonArray::fromStringList(ids) } });
    } else if (m_area == Area::Rows) {
        setArea(Area::Sections);
    } else {
        Q_EMIT closeRequested();
    }
}

} // namespace ambient
