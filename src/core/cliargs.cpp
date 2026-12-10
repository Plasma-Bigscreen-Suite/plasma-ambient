#include "cliargs.h"

#include "settings.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

namespace ambient {

using namespace Qt::StringLiterals;

namespace {

Invocation invalid(const QString &error)
{
    Invocation invocation;
    invocation.error = error;
    return invocation;
}

Invocation execute(const QJsonObject &request)
{
    Invocation invocation;
    invocation.action = Invocation::Action::Execute;
    invocation.request = request;
    return invocation;
}

// Turns key=value text into the JSON type the setting has. The service checks the value again.
bool typedValue(const QString &key, const QString &text, QJsonValue *value, QString *error)
{
    const KeySpec *spec = findSettingKey(key);
    if (!spec || spec->fileOnly) {
        *error = u"unknown setting: "_s + key.left(64);
        return false;
    }
    static const QRegularExpression whole(u"^-?\\d{1,9}$"_s);
    switch (spec->type) {
    case KeyType::Bool:
        if (text != "true"_L1 && text != "false"_L1) {
            *error = key + u" takes true or false"_s;
            return false;
        }
        *value = text == "true"_L1;
        return true;
    case KeyType::Int:
        if (!whole.match(text).hasMatch()) {
            *error = key + u" takes a whole number"_s;
            return false;
        }
        *value = text.toInt();
        return true;
    case KeyType::Ids:
    case KeyType::Names:
        *value = QJsonArray::fromStringList(text.isEmpty() ? QStringList() : text.split(u','));
        return true;
    case KeyType::Date:
        *value
            = text == "none"_L1 || text.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(text);
        return true;
    case KeyType::Choice:
    case KeyType::Collection:
    case KeyType::OptionalId: // file-only: refused above
        break;
    }
    *value = text;
    return true;
}

Invocation configure(const QList<QPair<QString, QString>> &pairs)
{
    if (pairs.isEmpty())
        return invalid(u"configure needs at least one key=value"_s);
    QJsonObject request { { u"command"_s, u"configure"_s } };
    for (const auto &[key, text] : pairs) {
        if (key == "command"_L1 || key == "id"_L1 || request.contains(key))
            return invalid(u"a setting is given twice or is not a setting: "_s + key.left(64));
        QJsonValue value;
        QString error;
        if (!typedValue(key, text, &value, &error))
            return invalid(error);
        request.insert(key, value);
    }
    return execute(request);
}

} // namespace

Invocation parseCommandLine(const QStringList &arguments)
{
    if (arguments.isEmpty())
        return invalid(u"no command given"_s);
    const QString command = arguments.constFirst();
    const QStringList rest = arguments.mid(1);
    if (arguments.size() == 1 && command.startsWith("plasma-ambient:"_L1))
        return parseLink(command);
    if (command == "--help"_L1 || command == "-h"_L1 || command == "help"_L1) {
        Invocation help;
        help.action = Invocation::Action::Help;
        return help;
    }
    if (command == "--version"_L1 && rest.isEmpty()) {
        Invocation version;
        version.action = Invocation::Action::Version;
        return version;
    }
    if ((command == "settings"_L1 || command == "update"_L1) && rest.isEmpty()) {
        Invocation invocation;
        invocation.action
            = command == "settings"_L1 ? Invocation::Action::Settings : Invocation::Action::Update;
        return invocation;
    }
    if ((command == "stop"_L1 || command == "next"_L1) && rest.isEmpty())
        return execute(QJsonObject { { u"command"_s, command } });
    if (command == "state"_L1 && rest.isEmpty())
        return execute(QJsonObject { { u"command"_s, u"get_state"_s } });
    if (command == "start"_L1) {
        if (rest.isEmpty())
            return execute(QJsonObject { { u"command"_s, u"start"_s } });
        if (rest.size() == 2 && rest[0] == "--reason"_L1)
            return execute(QJsonObject { { u"command"_s, u"start"_s }, { u"reason"_s, rest[1] } });
        return invalid(u"start takes only --reason REASON"_s);
    }
    if (command == "configure"_L1) {
        QList<QPair<QString, QString>> pairs;
        for (const QString &argument : rest) {
            const qsizetype equals = argument.indexOf(u'=');
            if (equals <= 0)
                return invalid(u"configure takes key=value arguments"_s);
            pairs.append({ argument.left(equals), argument.mid(equals + 1) });
        }
        return configure(pairs);
    }
    return invalid(u"unknown command or wrong arguments: "_s + command.left(64));
}

Invocation parseLink(const QString &link)
{
    const QUrl url(link, QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != "plasma-ambient"_L1 || !url.userInfo().isEmpty()
        || url.hasFragment() || url.port() != -1)
        return invalid(u"not a plasma-ambient link"_s);
    QString command = url.host();
    QString path = url.path();
    if (command.isEmpty()) {
        command = path; // plasma-ambient:start
        path.clear();
    }
    if (!path.isEmpty() && path != "/"_L1)
        return invalid(u"a link has no path"_s);
    QList<QPair<QString, QString>> pairs;
    for (const auto &[key, value] : QUrlQuery(url).queryItems(QUrl::FullyDecoded))
        pairs.append({ key, value });
    if (command == "configure"_L1)
        return configure(pairs);
    if (command == "start"_L1) {
        if (pairs.isEmpty())
            return execute(QJsonObject { { u"command"_s, u"start"_s } });
        if (pairs.size() == 1 && pairs[0].first == "reason"_L1)
            return execute(
                QJsonObject { { u"command"_s, u"start"_s }, { u"reason"_s, pairs[0].second } });
        return invalid(u"start takes only reason"_s);
    }
    if ((command == "stop"_L1 || command == "next"_L1) && pairs.isEmpty())
        return execute(QJsonObject { { u"command"_s, command } });
    return invalid(u"a link can start, stop, next or configure"_s);
}

QString usage()
{
    return uR"(Usage: plasma-ambient COMMAND

  start [--reason REASON]   show Ambient now (not while the session is locked)
  stop                      stop showing Ambient
  next                      show the next picture
  state                     print the state as JSON
  configure KEY=VALUE...    change settings, for example interval=60 show_music=false
                            lists are comma separated (albums=ID,ID); dates are YYYY-MM-DD or none
  settings                  open the settings on the television
  update                    install a newer release if there is one
  --version                 print the version
  plasma-ambient://...      run a link: start, stop, next, configure?KEY=VALUE
)"_s;
}

} // namespace ambient
