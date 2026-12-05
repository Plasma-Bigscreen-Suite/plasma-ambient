#include "settingswindow.h"

#include "controller.h"

#include <QLoggingCategory>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickView>

Q_LOGGING_CATEGORY(lcSettingsView, "ambient.settings.view")

namespace ambient {

namespace {

const auto kSettingsUrl = QStringLiteral("qrc:/qt/qml/org/bigscreen/ambient/Settings.qml");

} // namespace

SettingsWindow::SettingsWindow(Controller &controller, SettingsStore &store, ImmichClient &immich,
    SettingsController::ApplySecrets applySecrets, QObject *parent)
    : QObject(parent), m_controller(controller), m_store(store), m_immich(immich),
      m_applySecrets(std::move(applySecrets))
{
}

SettingsWindow::~SettingsWindow()
{
    close();
}

QWindow *SettingsWindow::window() const
{
    return m_view;
}

QString SettingsWindow::checkView()
{
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl(kSettingsUrl));
    return component.isReady() ? QString() : component.errorString();
}

bool SettingsWindow::open()
{
    if (m_controller.inputs().locked) {
        qCInfo(lcSettingsView) << "not opening the settings while the session is locked";
        return false;
    }
    if (m_view) {
        m_view->raise();
        m_view->requestActivate();
        return true;
    }
    m_model = std::make_unique<SettingsController>(m_controller, m_store, m_immich, m_applySecrets);
    // Closing from inside a key handler of the view: the view goes once the handler is done.
    connect(m_model.get(), &SettingsController::closeRequested, this, &SettingsWindow::close,
        Qt::QueuedConnection);
    m_view = new QQuickView;
    m_view->setTitle(QStringLiteral("Ambient settings"));
    m_view->setColor(QColor(0x14, 0x18, 0x1f));
    m_view->setResizeMode(QQuickView::SizeRootObjectToView);
    m_view->setInitialProperties(
        { { QStringLiteral("settings"), QVariant::fromValue(m_model.get()) } });
    m_view->setSource(QUrl(kSettingsUrl));
    m_view->showFullScreen();
    m_view->requestActivate();
    qCInfo(lcSettingsView) << "settings shown";
    Q_EMIT openChanged(true);
    return true;
}

void SettingsWindow::close()
{
    if (!m_view)
        return;
    delete m_view;
    m_view = nullptr;
    m_model.reset();
    qCInfo(lcSettingsView) << "settings closed";
    Q_EMIT openChanged(false);
}

} // namespace ambient
