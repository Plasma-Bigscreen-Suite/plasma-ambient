#include "ambientwindow.h"

#include "controller.h"
#include "viewbridge.h"

#include <QLoggingCategory>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(AmbientViewsPlugin)

Q_LOGGING_CATEGORY(lcView, "ambient.view")

namespace ambient {

namespace {

const auto kViewUrl = QStringLiteral("qrc:/qt/qml/org/bigscreen/ambient/Ambient.qml");

} // namespace

AmbientWindow::AmbientWindow(Controller &controller, ViewBridge &bridge, QObject *parent)
    : QObject(parent), m_controller(controller), m_bridge(bridge)
{
    connect(&controller, &Controller::sessionChanged, this, &AmbientWindow::onSession);
}

AmbientWindow::~AmbientWindow()
{
    destroy();
}

QWindow *AmbientWindow::window() const
{
    return m_view;
}

QString AmbientWindow::checkView()
{
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl(kViewUrl));
    return component.isReady() ? QString() : component.errorString();
}

void AmbientWindow::onSession(Session session)
{
    if (session == Session::None)
        destroy();
    else if (!m_view)
        create();
}

void AmbientWindow::create()
{
    m_view = new QQuickView;
    m_view->setTitle(QStringLiteral("Ambient"));
    m_view->setColor(Qt::black);
    m_view->setCursor(Qt::BlankCursor);
    m_view->setResizeMode(QQuickView::SizeRootObjectToView);
    if (!m_importPaths.isEmpty())
        m_view->engine()->setImportPathList(
            m_importPaths + QStringList { QStringLiteral("qrc:/qt/qml") });
    m_view->setInitialProperties({ { QStringLiteral("bridge"), QVariant::fromValue(&m_bridge) } });
    m_view->setSource(QUrl(kViewUrl));
    m_view->installEventFilter(this);
    m_view->showFullScreen();
    m_bridge.setViewSize(m_view->size(), m_view->devicePixelRatio());
    qCInfo(lcView) << "window shown," << m_view->size();
}

void AmbientWindow::destroy()
{
    if (!m_view)
        return;
    delete m_view;
    m_view = nullptr;
    setExposed(false);
    qCInfo(lcView) << "window closed";
}

void AmbientWindow::setExposed(bool exposed)
{
    if (exposed == m_exposed)
        return;
    m_exposed = exposed;
    m_bridge.setRunning(exposed);
    Q_EMIT exposedChanged(exposed);
}

bool AmbientWindow::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::KeyPress:
    case QEvent::MouseButtonPress:
    case QEvent::Wheel:
    case QEvent::TouchBegin:
        // Later events of the same gesture find no window; nothing reaches the view.
        QMetaObject::invokeMethod(&m_controller, &Controller::endByInput, Qt::QueuedConnection);
        return true;
    case QEvent::KeyRelease:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
        return true;
    case QEvent::Expose:
        setExposed(m_view->isExposed());
        break;
    case QEvent::Resize:
    case QEvent::DevicePixelRatioChange:
        m_bridge.setViewSize(m_view->size(), m_view->devicePixelRatio());
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}

} // namespace ambient
