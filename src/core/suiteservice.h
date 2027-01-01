// Where systemd does not run Ambient, the suite's command does what systemctl would
// (`bigscreen-suite service`, the suite's docs/contracts.md, section 19). install.sh writes
// services.json into the data directory in exactly that case, so the file is also the record of
// which of the two it is; on systemd there is none. Its "backend" is "none" where not even the
// suite runs the services.
#pragma once

#include <QByteArray>
#include <QString>

namespace ambient {

inline constexpr auto kServicesFile = "services.json";

struct SuiteUnit {
    bool installed = false; // the suite knows it
    bool missing = false; // the suite says that it does not know it; neither: it did not say
    bool enabled = false;
    QString active; // active, inactive, failed, or waiting: it starts at the next login
};

// What `bigscreen-suite service status NAME --json` said, by its exit status and what it printed;
// both have to agree.
SuiteUnit parseSuiteUnit(int code, const QByteArray &json);

// Whether services.json, as `json`, says that nothing runs the services.
bool startedByHand(const QByteArray &json);

// The suite's command, where the suite always puts it.
QString suiteCommand();

} // namespace ambient
