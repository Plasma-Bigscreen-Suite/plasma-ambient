#include "suiteservice.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>

namespace ambient {

using namespace Qt::StringLiterals;

SuiteUnit parseSuiteUnit(int code, const QByteArray &json)
{
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    const QString load = object.value("load"_L1).toString();
    SuiteUnit unit;
    unit.installed = load == "loaded"_L1 && (code == 0 || code == 3); // up, or not up
    unit.missing = load == "not-found"_L1 && code == 4;
    unit.enabled = object.value("enabled"_L1).toBool();
    unit.active = object.value("active"_L1).toString();
    return unit;
}

bool startedByHand(const QByteArray &json)
{
    return QJsonDocument::fromJson(json).object().value("backend"_L1).toString() == "none"_L1;
}

QString suiteCommand()
{
    return QDir::homePath() + u"/.local/bin/bigscreen-suite"_s;
}

} // namespace ambient
