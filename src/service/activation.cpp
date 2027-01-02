#include "activation.h"

#include "controller.h"
#include "displayclient.h"
#include "inhibitionwatcher.h"
#include "lockwatcher.h"
#include "mpriswatcher.h"
#include "peerwatcher.h"

#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcActivation, "ambient.activation")

namespace ambient {

Activation::Activation(Controller &controller, IdleSource &idle, const Clock &clock,
    QDBusConnection bus, QObject *parent)
    : QObject(parent), m_controller(controller), m_idle(idle), m_clock(clock),
      m_lock(std::make_unique<LockWatcher>(bus)), m_display(std::make_unique<DisplayClient>(bus)),
      m_inhibitions(std::make_unique<InhibitionWatcher>(bus)),
      m_glance(std::make_unique<PeerWatcher>(QStringLiteral("org.bigscreen.Glance"), bus)),
      m_assist(std::make_unique<PeerWatcher>(QStringLiteral("org.bigscreen.Assist"), bus)),
      m_players(std::make_unique<MprisWatcher>(bus, clock))
{
    m_recheck.setSingleShot(true);
    connect(&m_recheck, &QTimer::timeout, this, &Activation::refreshPlayers);
    connect(&m_idle, &IdleSource::idleChanged, this,
        [this](bool idle) { update([idle](PolicyInputs &inputs) { inputs.idle = idle; }); });
    connect(m_lock.get(), &LockWatcher::lockedChanged, this, [this](bool locked) {
        update([locked](PolicyInputs &inputs) { inputs.locked = locked; });
        Q_EMIT lockedChanged(locked);
    });
    m_controller.useDisplay(*m_display);
    connect(m_display.get(), &DisplayClient::takenChanged, this, [this](bool taken) {
        update([taken](PolicyInputs &inputs) { inputs.displayTaken = taken; });
        Q_EMIT displayTakenChanged(taken);
    });
    connect(m_inhibitions.get(), &InhibitionWatcher::inhibitedChanged, this,
        [this](bool on) { update([on](PolicyInputs &inputs) { inputs.inhibited = on; }); });
    connect(m_glance.get(), &PeerWatcher::stateChanged, this, [this](const QString &state) {
        update([&state](PolicyInputs &inputs) { inputs.glanceState = state; });
    });
    connect(m_assist.get(), &PeerWatcher::stateChanged, this, [this](const QString &state) {
        update([&state](PolicyInputs &inputs) { inputs.assistState = state; });
    });
    connect(m_players.get(), &MprisWatcher::changed, this, &Activation::refreshPlayers);
    connect(&m_controller, &Controller::settingsChanged, this, &Activation::applySettings);
    applySettings();
}

Activation::~Activation() = default;

void Activation::applySettings()
{
    const Settings &settings = m_controller.settings();
    m_inhibitions->setIgnored(settings.ignoredInhibitors());
    m_players->setMusicPlayers(settings.musicPlayers());
    const std::chrono::milliseconds timeout = std::chrono::seconds(settings.idleTimeout());
    const IdleMode mode = settings.idleSource() == QLatin1String("input_only")
        ? IdleMode::InputOnly
        : IdleMode::HonourInhibitors;
    if (timeout == m_watchedTimeout && mode == m_watchedMode)
        return;
    m_watchedTimeout = timeout;
    m_watchedMode = mode;
    if (!m_idle.available())
        qCWarning(lcActivation)
            << "the compositor offers no idle notifications; only manual starts";
    m_idle.watch(timeout, mode);
    // A new watch starts with the user present.
    update([](PolicyInputs &inputs) { inputs.idle = false; });
}

void Activation::refreshPlayers()
{
    const QList<PlayerSnapshot> players = m_players->snapshots();
    update([&players](PolicyInputs &inputs) { inputs.players = players; });
}

void Activation::update(const std::function<void(PolicyInputs &)> &change)
{
    m_controller.updateInputs([this, &change](PolicyInputs &inputs) {
        change(inputs);
        inputs.releasedForMs = m_holds.observe(held(inputs), m_clock.monotonicMs());
    });
    scheduleRecheck();
}

void Activation::scheduleRecheck()
{
    const int seconds = secondsUntilRecheck(m_controller.inputs());
    if (seconds < 0) {
        m_recheck.stop();
        return;
    }
    // One second late, so the wait has passed when it is read again.
    m_recheck.start(std::chrono::seconds(seconds + 1));
}

} // namespace ambient
