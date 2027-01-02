#include "controller.h"

#include "bridgeclient.h"
#include "commands.h"
#include "displayclient.h"
#include "settingsstore.h"
#include "viewmodel.h"

#include <QLoggingCategory>

#include <utility>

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
    if (m_hold)
        inputs.sound = outputName(m_hold->output);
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
        if (m_stopping)
            return errorReply(request.id, Error::NotReady, QStringLiteral("Ambient is stopping"));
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

void Controller::useBridge(BridgeClient &bridge)
{
    m_bridge = &bridge;
    bridge.setActive([this] { return m_session != Session::None; });
    connect(&bridge, &BridgeClient::ownerLost, this, [this] {
        m_hold.reset();
        publish();
    });
    connect(&bridge, &BridgeClient::reconcileNeeded, this,
        [this] { m_bridge->reconcile(m_hold ? QSet<QString> { m_hold->id } : QSet<QString> { }); });
}

void Controller::shutdown(std::function<void()> done)
{
    const bool again = std::exchange(m_stopping, true);
    setSession(Session::None);
    if (m_ending == 0 || again)
        done();
    else
        m_stopped = std::move(done);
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
    if (m_stopping)
        return;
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
    // Whatever the bridge is still being asked for is not wanted any more.
    ++m_take;
    m_inputs.displayAsked = session == Session::Manual && m_display && m_display->taken();
    if (m_inputs.displayAsked) {
        // Before the bridge is asked: it finds the film paused then, and does not resume it.
        m_display->ask([this](bool back) { displayBack(back); });
        publish();
        Q_EMIT sessionDecided(session);
        return;
    }
    if (session == Session::Manual && m_bridge) {
        takeSound();
        publish();
        Q_EMIT sessionDecided(session);
        return;
    }
    if (session == Session::None)
        m_current.reset();
    const std::optional<Hold> hold = std::exchange(m_hold, std::nullopt);
    show();
    publish();
    Q_EMIT sessionDecided(session);
    // After the window has given the keyboard back.
    if (hold)
        endHold(*hold);
    if (m_bridge && session == Session::None)
        m_bridge->lookUpAbandoned();
    if (m_display && session == Session::None)
        m_display->release();
}

void Controller::displayBack(bool back)
{
    m_inputs.displayAsked = false;
    if (!back)
        setSession(Session::None);
    else if (m_bridge)
        takeSound();
    else
        show();
}

void Controller::takeSound()
{
    // Nothing is mapped until the bridge has answered: an application that pauses when it loses
    // the keyboard must still be playing when the bridge looks.
    m_bridge->take(
        QStringLiteral("ambient_manual"), [this, take = m_take] { return take == m_take; },
        [this, take = m_take](const std::optional<Hold> &hold) { taken(take, hold); });
}

void Controller::taken(quint64 take, const std::optional<Hold> &hold)
{
    if (take != m_take) {
        // Stopped meanwhile.
        if (hold)
            endHold(*hold);
        return;
    }
    m_hold = hold;
    show();
    publish();
}

void Controller::endHold(const Hold &hold)
{
    ++m_ending;
    m_bridge->end(hold.id, [this] {
        if (--m_ending == 0 && m_stopped)
            std::exchange(m_stopped, nullptr)();
    });
}

void Controller::show()
{
    if (m_shown == m_session)
        return;
    m_shown = m_session;
    Q_EMIT sessionChanged(m_shown);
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
