#include "updaterecord.h"

#include "commands.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace ambient {

using namespace Qt::StringLiterals;

QByteArray updateRecordToJson(const UpdateRecord &record)
{
    return QJsonDocument(
        QJsonObject { { u"checked"_s, record.checked }, { u"result"_s, record.result },
            { u"staged"_s, record.staged }, { u"reason"_s, record.reason } })
        .toJson();
}

UpdateRecord parseUpdateRecord(const QByteArray &json)
{
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    UpdateRecord record { object.value("checked"_L1).toString(),
        object.value("result"_L1).toString(), object.value("staged"_L1).toString(),
        object.value("reason"_L1).toString() };
    static const QRegularExpression tag(u"^v\\d+\\.\\d+\\.\\d+$"_s);
    if (!tag.match(record.staged).hasMatch()) {
        record.staged.clear();
        record.reason.clear();
    }
    return record;
}

QString waitingRelease(const UpdateRecord &record, const QString &installed, const QStringList &bad)
{
    if (record.staged.isEmpty() || bad.contains(record.staged)
        || !isNewer(parseVersion(record.staged), parseVersion(installed)))
        return { };
    return record.staged;
}

} // namespace ambient
