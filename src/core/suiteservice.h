// Where systemd does not run Ambient, the suite's command does what systemctl would
// (`bigscreen-suite service`, the suite's docs/contracts.md, section 19). install.sh writes
// services.json into the data directory in exactly that case, so the file is also the record of
// which of the two it is; on systemd there is none.
#pragma once

#include <QByteArray>
#include <QString>

namespace ambient {

inline constexpr auto kServicesFile = "services.json";

struct SuiteUnit {
    bool installed = false; // the suite knows it
    bool enabled = false;
    QString active; // active, inactive, failed, or waiting: it starts at the next login
};

// What `bigscreen-suite service status NAME --json` printed; anything unreadable reads as a unit
// that is not installed.
SuiteUnit parseSuiteUnit(const QByteArray &json);

// The suite's command, where the suite always puts it.
QString suiteCommand();

} // namespace ambient
