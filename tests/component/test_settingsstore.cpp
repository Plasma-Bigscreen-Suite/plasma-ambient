#include "settingsstore.h"

#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

const QStringList collections = { u"all"_s, u"mountains"_s };

QByteArray read(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(contents);
}

} // namespace

class TestSettingsStore : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void defaultDirectoryIsUnderTheConfigHome()
    {
        QVERIFY(SettingsStore::defaultDirectory().endsWith(u"/plasma-ambient"_s));
    }

    void missingFileGivesDefaults()
    {
        QTemporaryDir temp;
        SettingsStore store(temp.filePath(u"config"_s));
        QCOMPARE(store.directory(), temp.filePath(u"config"_s));
        QCOMPARE(store.load(collections), Settings());
        QVERIFY(store.problem().isEmpty());
        const Secrets secrets = store.loadSecrets();
        QVERIFY(!secrets.configured());
        QVERIFY(!QFile::exists(temp.filePath(u"config"_s)));
    }

    void savesAtomicallyAndReloads()
    {
        QTemporaryDir temp;
        SettingsStore store(temp.filePath(u"config"_s));
        const ConfigureResult changed = configure(Settings(),
            { { u"interval"_s, 60 }, { u"collection"_s, u"mountains"_s } }, collections);
        QVERIFY(changed.ok);
        QVERIFY(store.save(changed.settings));
        QVERIFY(store.problem().isEmpty());
        QCOMPARE(QDir(temp.filePath(u"config"_s)).entryList(QDir::Files),
            QStringList { u"settings.json"_s });
        SettingsStore again(temp.filePath(u"config"_s));
        const Settings loaded = again.load(collections);
        QCOMPARE(loaded.interval(), 60);
        QCOMPARE(loaded.collection(), u"mountains"_s);
    }

    void secretsAre0600In0700()
    {
        QTemporaryDir temp;
        const QString dir = temp.filePath(u"config"_s);
        SettingsStore store(dir);
        QVERIFY(store.saveSecrets({ u"https://photos.example"_s, u"secret-key"_s }));
        QCOMPARE(QFile::permissions(dir) & 0x7777,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                | QFileDevice::ReadUser | QFileDevice::WriteUser | QFileDevice::ExeUser);
        QCOMPARE(QFile::permissions(dir + u"/secrets.json"_s) & 0x7777,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser
                | QFileDevice::WriteUser);
        const Secrets secrets = store.loadSecrets();
        QVERIFY(secrets.configured());
        QCOMPARE(secrets.immichUrl, u"https://photos.example"_s);
        QCOMPARE(secrets.immichApiKey, u"secret-key"_s);
    }

    void corruptFileKeepsDefaultsAndIsNotOverwrittenUntilSave()
    {
        QTemporaryDir temp;
        const QString path = temp.filePath(u"settings.json"_s);
        writeFile(path, "{ not json");
        SettingsStore store(temp.path());
        QCOMPARE(store.load(collections), Settings());
        QVERIFY(store.problem().contains(u"not a JSON object"_s));
        QCOMPARE(read(path), QByteArray("{ not json"));
        QVERIFY(store.save(Settings()));
        QVERIFY(QJsonDocument::fromJson(read(path)).isObject());
    }

    void unreadableFileKeepsDefaults()
    {
        QTemporaryDir temp;
        QVERIFY(QDir(temp.path()).mkdir(u"settings.json"_s));
        SettingsStore store(temp.path());
        QCOMPARE(store.load(collections), Settings());
        QVERIFY(store.problem().startsWith(u"cannot read"_s));
        QVERIFY(!store.save(Settings()));
        QVERIFY(store.problem().startsWith(u"cannot write"_s));
    }

    void directoryThatCannotBeMadeFails()
    {
        QTemporaryDir temp;
        writeFile(temp.filePath(u"file"_s), "x");
        SettingsStore store(temp.filePath(u"file/config"_s));
        QVERIFY(!store.saveSecrets({ }));
        QVERIFY(store.problem().startsWith(u"cannot create"_s));
    }

    void secretsNeverAppearInSettingsJson()
    {
        QTemporaryDir temp;
        SettingsStore store(temp.path());
        QVERIFY(store.saveSecrets({ u"https://photos.example"_s, u"secret-key"_s }));
        QVERIFY(store.save(Settings()));
        const QByteArray settings = read(temp.filePath(u"settings.json"_s));
        QVERIFY(!settings.contains("secret-key"));
        QVERIFY(!settings.contains("photos.example"));
    }
};

QTEST_GUILESS_MAIN(TestSettingsStore)
#include "test_settingsstore.moc"
