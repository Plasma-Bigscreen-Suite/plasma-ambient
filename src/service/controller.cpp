#include "controller.h"

#include "commands.h"
#include "settingsstore.h"
#include "viewmodel.h"

#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcPolicy, "ambient.policy")

namespace ambient {

namespace {

void applyToInputs(const Settings &settings, PolicyInputs &inputs)
{
    inputs.enabled = settings.enabled();
    inputs.pausedVideoTimeout = settings.pausedVideoTimeout();
    inputs.idleTimeout = settings.idleTimeout();
}

} // namespace

Controller::Controller(SettingsStore &store, const QString &version, QObject *parent)
    : QObject(parent), m_store(store), m_version(version), m_collections(scenicCollections())
{
    for (const Collection &collection : m_collections)
        m_collectionIds.append(collection.id);
    m_settings = m_store.load(m_collectionIds);
    if (!m_store.problem().isEmpty())
        qCWarning(lcPolicy) << m_store.problem();
    applyToInputs(m_settings, m_inputs);
    m_published = getState();
    m_publishedState = state();
}

QString Controller::version() const
{
    return m_version;
}

QString Controller::state() const
{
    return m_session == Session::None ? QStringLiteral("idle") : QStringLiteral("active");
}

QJsonObject Controller::getState() const
{
    StateInputs inputs;
    inputs.version = m_version;
    inputs.ready = true;
    inputs.state = state();
    inputs.capabilities = commandNames();
    inputs.settings = m_settings;
    inputs.collections = m_collections;
    inputs.immichConfigured = m_immichConfigured;
    inputs.immichConnected = m_immichConnected;
    inputs.current = m_current;
    inputs.pictures = m_pictures;
    inputs.footage = m_footage;
    return stateJson(inputs);
}

QByteArray Controller::execute(const QByteArray &text)
{
    const ParsedRequest parsed = parseRequest(text);
    if (!parsed.request.id.isEmpty() && m_replies.contains(parsed.request.id))
        return m_replies.reply(parsed.request.id);
    const QByteArray reply = parsed.ok
        ? run(parsed.request)
        : errorReply(parsed.request.id, parsed.error, parsed.message);
    if (!parsed.request.id.isEmpty())
        m_replies.insert(parsed.request.id, reply);
    return reply;
}

QByteArray Controller::run(const Request &request)
{
    const CommandCheck check = checkCommand(request);
    if (!check.ok)
        return errorReply(request.id, check.error, check.message);
    const QString &command = request.command;
    if (command == QLatin1String("configure"))
        return runConfigure(request);
    if (command == QLatin1String("get_state"))
        return okReply(request.id, getState());
    if (command == QLatin1String("start")) {
        if (m_inputs.locked)
            return errorReply(request.id, Error::Locked, QStringLiteral("the session is locked"));
        m_inputs.startRequested = true;
        evaluate();
        m_inputs.startRequested = false;
        return okReply(request.id, { });
    }
    if (command == QLatin1String("stop")) {
        setSession(Session::None);
        return okReply(request.id, { });
    }
    // next: checkCommand accepts only the five commands.
    if (m_session == Session::None)
        return errorReply(request.id, Error::NotReady, QStringLiteral("Ambient is not showing"));
    Q_EMIT nextRequested();
    return okReply(request.id, { });
}

QByteArray Controller::runConfigure(const Request &request)
{
    const ConfigureResult result = configure(m_settings, request.arguments, m_collectionIds);
    if (!result.ok)
        return errorReply(request.id, result.error, result.message);
    if (request.arguments.value(QLatin1String("source")) == QLatin1String("immich")
        && !m_immichConfigured) {
        return errorReply(request.id, Error::NotReady,
            QStringLiteral("Immich is not set up: enter the server and key on the television"));
    }
    if (!applySettings(result.settings))
        return errorReply(
            request.id, Error::Internal, QStringLiteral("the settings were not saved"));
    return okReply(request.id, m_settings.configurable());
}

bool Controller::applySettings(const Settings &settings)
{
    if (!m_store.save(settings)) {
        qCWarning(lcPolicy) << m_store.problem();
        return false;
    }
    const bool changed = !(settings == m_settings);
    m_settings = settings;
    if (changed) {
        applyToInputs(m_settings, m_inputs);
        Q_EMIT settingsChanged();
        evaluate();
        publish();
    }
    return true;
}

void Controller::updateInputs(const std::function<void(PolicyInputs &)> &change)
{
    change(m_inputs);
    evaluate();
}

void Controller::endByInput()
{
    m_inputs.idle = false;
    setSession(Session::None);
}

void Controller::setCurrent(const std::optional<MediaItem> &item)
{
    m_current = item;
    publish();
}

void Controller::setImmichStatus(bool configured, bool connected)
{
    m_immichConfigured = configured;
    m_immichConnected = connected;
    publish();
}

void Controller::setPictureCounts(const PictureCounts &counts)
{
    m_pictures = counts;
    publish();
}

void Controller::setFootage(const FootageStatus &footage)
{
    m_footage = footage;
    publish();
}

void Controller::evaluate()
{
    const Decision decision = decide(m_inputs, m_session);
    if (decision.session == Session::None && decision.blocker != m_blocker
        && decision.blocker != Blocker::NotIdle) {
        qCInfo(lcPolicy).noquote() << "not starting:" << blockerName(decision.blocker);
    }
    m_blocker = decision.blocker;
    setSession(decision.session);
}

void Controller::setSession(Session session)
{
    if (session == m_session)
        return;
    m_session = session;
    if (session == Session::None)
        m_current.reset();
    Q_EMIT sessionChanged(session);
    publish();
}

void Controller::publish()
{
    const QJsonObject now = getState();
    if (now == m_published)
        return;
    m_published = now;
    if (state() != m_publishedState) {
        m_publishedState = state();
        Q_EMIT statePropertyChanged(m_publishedState);
    }
    Q_EMIT stateChanged();
}

} // namespace ambient
