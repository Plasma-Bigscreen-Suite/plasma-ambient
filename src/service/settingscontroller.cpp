#include "settingscontroller.h"

#include "controller.h"
#include "immich.h"
#include "immichclient.h"
#include "scenic.h"
#include "settings.h"

#include <QJsonArray>
#include <QLoggingCategory>

#include <algorithm>
#include <array>

Q_LOGGING_CATEGORY(lcSettingsWindow, "ambient.settings")

namespace ambient {

namespace {

using namespace Qt::StringLiterals;

struct RowSpec {
    const char *key;
    const char *label;
    const char *kind;
};

constexpr std::array kRows {
    RowSpec { "enabled", "Start when idle", "toggle" },
    RowSpec { "source", "Pictures from", "choice" },
    RowSpec { "collection", "Collection", "choice" },
    RowSpec { "style", "Motion style", "choice" },
    RowSpec { "interval", "Each picture for", "number" },
    RowSpec { "idle_timeout", "Start after", "number" },
    RowSpec { "show_clock", "Clock", "toggle" },
    RowSpec { "show_date", "Date", "toggle" },
    RowSpec { "show_music", "Playing song", "toggle" },
    RowSpec { "motion", "Movement", "choice" },
    RowSpec { "cache_limit_mb", "Space for pictures", "number" },
    RowSpec { "immich_server", "Immich server", "text" },
    RowSpec { "immich_key", "Immich API key", "secret" },
    RowSpec { "test_connection", "Test connection", "action" },
    RowSpec { "albums", "Albums", "picker" },
    RowSpec { "people", "People", "picker" },
    RowSpec { "people_match", "With several people", "choice" },
    RowSpec { "favorites", "Favourites only", "toggle" },
    RowSpec { "media", "Show", "choice" },
};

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
    return { 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536 };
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

QString size(int megabytes)
{
    if (megabytes < 1024)
        return u"%1 MB"_s.arg(megabytes);
    return u"%1 GB"_s.arg(QString::number(megabytes / 1024.0, 'g', 3));
}

int limitOf(const QString &picker)
{
    return findSettingKey(picker)->maximum;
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
    ImmichClient &immich, ApplySecrets applySecrets, QObject *parent)
    : QObject(parent), m_controller(controller), m_store(store), m_immich(immich),
      m_applySecrets(std::move(applySecrets)), m_secrets(m_store.loadSecrets())
{
    for (const Collection &collection : scenicCollections()) {
        m_collectionIds.append(collection.id);
        m_collectionNames.append(collection.name);
    }
    connect(&m_controller, &Controller::settingsChanged, this, &SettingsController::rowsChanged);
}

QString SettingsController::keyAt(int row) const
{
    return row >= 0 && row < int(kRows.size()) ? QString::fromLatin1(kRows[row].key) : QString();
}

QVariantList SettingsController::rows() const
{
    const Settings &settings = m_controller.settings();
    const QJsonObject values = settings.toJson();
    QVariantList rows;
    for (const RowSpec &spec : kRows) {
        const QString key = QString::fromLatin1(spec.key);
        const QString kind = QString::fromLatin1(spec.kind);
        QString value;
        if (kind == "toggle"_L1) {
            value = values.value(key).toBool() ? u"On"_s : u"Off"_s;
        } else if (key == "collection"_L1) {
            value = m_collectionNames.value(m_collectionIds.indexOf(settings.collection()));
        } else if (kind == "choice"_L1) {
            value = choiceLabels().value(key + u'/' + values.value(key).toString());
        } else if (key == "cache_limit_mb"_L1) {
            value = size(values.value(key).toInt());
        } else if (kind == "number"_L1) {
            value = duration(values.value(key).toInt());
        } else if (key == "immich_server"_L1) {
            value = m_secrets.immichUrl.isEmpty() ? u"Not set"_s : m_secrets.immichUrl;
        } else if (key == "immich_key"_L1) {
            // Only whether there is one; never any of it.
            value = m_secrets.immichApiKey.isEmpty() ? u"Not set"_s : u"••••••••"_s;
        } else if (kind == "picker"_L1) {
            const qsizetype count = values.value(key).toArray().size();
            value = count == 0 ? (key == "albums"_L1 ? u"All"_s : u"Anyone"_s)
                               : u"%1 chosen"_s.arg(count);
        }
        rows.append(
            QVariantMap { { u"key"_s, key }, { u"label"_s, QString::fromLatin1(spec.label) },
                { u"value"_s, value }, { u"kind"_s, kind } });
    }
    return rows;
}

QString SettingsController::editText() const
{
    return m_editing == "immich_server"_L1 ? m_secrets.immichUrl : QString();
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

bool SettingsController::apply(const QJsonObject &arguments)
{
    // The rows offer only valid values, so a refusal here is not expected; it is shown all the
    // same, and nothing is applied.
    const ConfigureResult result = configure(m_controller.settings(), arguments, m_collectionIds);
    if (!result.ok || !m_controller.applySettings(result.settings)) {
        setMessage(result.ok ? u"The settings could not be saved"_s : result.message);
        return false;
    }
    Q_EMIT rowsChanged();
    return true;
}

void SettingsController::step(int row, int delta)
{
    const QString key = keyAt(row);
    const QString kind = key.isEmpty() ? QString() : QString::fromLatin1(kRows[row].kind);
    const QJsonObject values = m_controller.settings().toJson();
    if (kind == "toggle"_L1) {
        apply({ { key, !values.value(key).toBool() } });
    } else if (kind == "choice"_L1) {
        const QStringList choices = key == "collection"_L1
            ? m_collectionIds
            : QString::fromLatin1(findSettingKey(key)->choices).split(u'|');
        const qsizetype count = choices.size();
        const qsizetype index = choices.indexOf(values.value(key).toString());
        const QString next = choices.at(((index + delta) % count + count) % count);
        if (key == "source"_L1 && next == "immich"_L1 && !m_immich.configured()) {
            setMessage(u"Enter the Immich server and key first"_s);
            return;
        }
        apply({ { key, next } });
    } else if (kind == "number"_L1) {
        const int current = values.value(key).toInt();
        const QList<int> steps = presets(key);
        int next = current;
        if (delta > 0) {
            const auto it = std::upper_bound(steps.begin(), steps.end(), current);
            if (it != steps.end())
                next = *it;
        } else {
            const auto it = std::lower_bound(steps.begin(), steps.end(), current);
            if (it != steps.begin())
                next = *(it - 1);
        }
        if (next != current)
            apply({ { key, next } });
    }
}

void SettingsController::activate(int row)
{
    const QString key = keyAt(row);
    const QString kind = key.isEmpty() ? QString() : QString::fromLatin1(kRows[row].kind);
    if (kind == "text"_L1 || kind == "secret"_L1) {
        m_editing = key;
        Q_EMIT editingChanged();
    } else if (kind == "action"_L1) {
        testConnection();
    } else if (kind == "picker"_L1) {
        openPicker(key);
    } else if (!kind.isEmpty()) {
        step(row, 1);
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
    m_applySecrets(secrets);
    Q_EMIT rowsChanged();
    return true;
}

bool SettingsController::submitText(const QString &text)
{
    Secrets secrets = m_secrets;
    if (m_editing == "immich_server"_L1) {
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
    } else if (m_editing == "immich_key"_L1) {
        const QString key = text.trimmed();
        if (key.size() > 512 || key.contains(u' ')) {
            setMessage(u"That is not an API key"_s);
            return false;
        }
        secrets.immichApiKey = key;
    } else {
        return false;
    }
    if (!saveSecrets(secrets))
        return false;
    m_editing.clear();
    Q_EMIT editingChanged();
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
            setMessage(
                connectionMessage(result, key == "albums"_L1 ? u"album.read"_s : u"person.read"_s));
            return;
        }
        const QStringList chosen = key == "albums"_L1 ? m_controller.settings().albums()
                                                      : m_controller.settings().people();
        m_items.clear();
        m_unlisted = chosen;
        for (const NamedId &entry : listed) {
            m_items.append({ entry.id, entry.name, chosen.contains(entry.id) });
            m_unlisted.removeAll(entry.id);
        }
        m_picker = key;
        setMessage(QString());
        Q_EMIT pickerChanged();
    };
    if (key == "albums"_L1)
        m_immich.albums(show);
    else
        m_immich.people(show);
}

void SettingsController::togglePicked(int index)
{
    if (m_picker.isEmpty() || index < 0 || index >= m_items.size())
        return;
    PickerItem &item = m_items[index];
    if (!item.selected) {
        qsizetype chosen = m_unlisted.size();
        for (const PickerItem &other : std::as_const(m_items))
            chosen += other.selected ? 1 : 0;
        const int limit = limitOf(m_picker);
        if (chosen >= limit) {
            setMessage(u"At most %1 %2"_s.arg(limit).arg(m_picker));
            return;
        }
    }
    item.selected = !item.selected;
    Q_EMIT pickerChanged();
}

void SettingsController::back()
{
    if (!m_editing.isEmpty()) {
        m_editing.clear();
        Q_EMIT editingChanged();
        return;
    }
    if (!m_picker.isEmpty()) {
        QStringList ids;
        for (const PickerItem &item : std::as_const(m_items)) {
            if (item.selected)
                ids.append(item.id);
        }
        ids.append(m_unlisted);
        const QString key = m_picker;
        m_picker.clear();
        m_items.clear();
        m_unlisted.clear();
        Q_EMIT pickerChanged();
        apply({ { key, QJsonArray::fromStringList(ids) } });
        return;
    }
    Q_EMIT closeRequested();
}

} // namespace ambient
