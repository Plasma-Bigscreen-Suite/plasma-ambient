#include "settingsstore.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSaveFile>
#include <QStandardPaths>

namespace ambient {

namespace {

const auto kSettingsFile = QStringLiteral("settings.json");
const auto kSecretsFile = QStringLiteral("secrets.json");
constexpr auto kOwnerOnly = QFileDevice::ReadOwner | QFileDevice::WriteOwner;

// The object stored in a file: empty when the file is missing; nullopt-like `ok` false when it
// cannot be read as a JSON object.
QJsonObject readObject(const QString &path, QString *problem)
{
    QFile file(path);
    if (!file.exists())
        return { };
    if (!file.open(QIODevice::ReadOnly)) {
        *problem = QStringLiteral("cannot read %1: %2").arg(path, file.errorString());
        return { };
    }
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    if (!document.isObject()) {
        *problem = QStringLiteral("%1 is not a JSON object, the defaults are used").arg(path);
        return { };
    }
    return document.object();
}

} // namespace

bool Secrets::configured() const
{
    return !immichUrl.isEmpty() && !immichApiKey.isEmpty();
}

SettingsStore::SettingsStore(const QString &directory) : m_directory(directory) { }

QString SettingsStore::defaultDirectory()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/plasma-ambient");
}

Settings SettingsStore::load(const QStringList &collections)
{
    m_problem.clear();
    return settingsFromJson(
        readObject(m_directory + u'/' + kSettingsFile, &m_problem), collections);
}

bool SettingsStore::save(const Settings &settings)
{
    return write(kSettingsFile, QJsonDocument(settings.toJson()).toJson());
}

Secrets SettingsStore::loadSecrets()
{
    m_problem.clear();
    const QJsonObject stored = readObject(m_directory + u'/' + kSecretsFile, &m_problem);
    return { stored.value(QLatin1String("immich_url")).toString(),
        stored.value(QLatin1String("immich_api_key")).toString() };
}

bool SettingsStore::saveSecrets(const Secrets &secrets)
{
    QJsonObject stored;
    stored.insert(QStringLiteral("immich_url"), secrets.immichUrl);
    stored.insert(QStringLiteral("immich_api_key"), secrets.immichApiKey);
    return write(kSecretsFile, QJsonDocument(stored).toJson());
}

bool SettingsStore::write(const QString &name, const QByteArray &contents)
{
    m_problem.clear();
    if (!QDir().mkpath(m_directory)
        || !QFile::setPermissions(m_directory, kOwnerOnly | QFileDevice::ExeOwner)) {
        m_problem = QStringLiteral("cannot create %1").arg(m_directory);
        return false;
    }
    QSaveFile file(m_directory + u'/' + name);
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(kOwnerOnly)
        || file.write(contents) != contents.size() || !file.commit()) {
        m_problem = QStringLiteral("cannot write %1: %2").arg(file.fileName(), file.errorString());
        return false;
    }
    return true;
}

} // namespace ambient
