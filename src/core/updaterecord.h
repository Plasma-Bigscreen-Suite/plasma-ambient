// What the updater did last, kept in <data dir>/update-state.json beside update.json for its next
// run, for the service (which starts the update again at good moments while a release waits) and
// for the settings window. A release that was staged but could not be switched to is remembered
// here until it is switched to, a newer one replaces it, or it fails; never dropped silently.
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace ambient {

inline constexpr auto kUpdateStateFile = "update-state.json";
// Why a staged release waits.
inline constexpr auto kWaitReason = "waiting until nothing is showing";

struct UpdateRecord {
    // When the updater last ran (ISO 8601, UTC); empty: never.
    QString checked;
    // What it found or did, one line.
    QString result;
    // The release staged and waiting ("v1.2.3"); empty: none.
    QString staged;
    // Why it waits.
    QString reason;

    bool operator==(const UpdateRecord &) const = default;
};

QByteArray updateRecordToJson(const UpdateRecord &record);
// Anything unreadable reads as an empty record; a staged value that is not a release tag is
// dropped.
UpdateRecord parseUpdateRecord(const QByteArray &json);

// The staged release still to be switched to: newer than `installed` and not one of `bad` (the
// tags that failed); empty otherwise.
QString waitingRelease(
    const UpdateRecord &record, const QString &installed, const QStringList &bad);

} // namespace ambient
