// The settings file and the secrets file in ~/.config/plasma-ambient/: written atomically, the
// secrets readable by the owner only.
#pragma once

#include "settings.h"

#include <QString>
#include <QStringList>

namespace ambient {

struct Secrets {
    QString immichUrl;
    QString immichApiKey;
    bool configured() const;
};

class SettingsStore {
public:
    // `directory` is created (mode 0700) on the first save.
    explicit SettingsStore(const QString &directory);

    static QString defaultDirectory();
    QString directory() const { return m_directory; }

    // A missing file gives the defaults; a corrupt one gives the defaults and is left alone until
    // the next save. `problem()` says what was wrong with the last load or save.
    Settings load(const QStringList &collections);
    bool save(const Settings &settings);

    Secrets loadSecrets();
    bool saveSecrets(const Secrets &secrets);

    QString problem() const { return m_problem; }

private:
    bool write(const QString &name, const QByteArray &contents);

    QString m_directory;
    QString m_problem;
};

} // namespace ambient
