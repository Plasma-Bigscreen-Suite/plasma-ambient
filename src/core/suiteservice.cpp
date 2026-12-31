#include "suiteservice.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>

namespace ambient {

using namespace Qt::StringLiterals;

SuiteUnit parseSuiteUnit(const QByteArray &json)
{
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    return { object.value("load"_L1).toString() == "loaded"_L1, object.value("enabled"_L1).toBool(),
        object.value("active"_L1).toString() };
}

QString suiteCommand()
{
    return QDir::homePath() + u"/.local/bin/bigscreen-suite"_s;
}

} // namespace ambient
