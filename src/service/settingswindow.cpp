#include "settingswindow.h"

#include "controller.h"
#include "scenethumbnails.h"

#include <QDir>
#include <QEventLoop>
#include <QIcon>
#include <QLoggingCategory>
#include <QPainter>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickView>
#include <QStandardPaths>
#include <QTimer>

Q_LOGGING_CATEGORY(lcSettingsView, "ambient.settings.view")

namespace ambient {

namespace {

const auto kSettingsUrl = QStringLiteral("qrc:/qt/qml/org/bigscreen/ambient/Settings.qml");

} // namespace

IconImages::IconImages() : QQuickImageProvider(QQuickImageProvider::Image) { }

QImage IconImages::requestImage(const QString &id, QSize *size, const QSize &requested)
{
    // Before its layout an Image may ask for nothing at all.
    const int asked = qMax(requested.width(), requested.height());
    const int side = asked > 0 ? asked : 64;
    QIcon icon = QIcon::fromTheme(id);
    if (icon.isNull())
        icon = QIcon::fromTheme(QLatin1String(kFallbackIcon));
    QImage image = icon.pixmap(side, side).toImage();
    if (image.isNull()) {
        // No icon theme at all: a light disc, so the layout keeps its shape.
        image = QImage(side, side, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(255, 255, 255, 200));
        painter.drawEllipse(QRectF(side * 0.15, side * 0.15, side * 0.7, side * 0.7));
    }
    *size = image.size();
    return image;
}

SettingsWindow::SettingsWindow(Controller &controller, SettingsStore &store, ImmichClient &immich,
    Updates &updates, SettingsHooks hooks, QObject *parent)
    : QObject(parent), m_controller(controller), m_store(store), m_immich(immich),
      m_updates(updates), m_hooks(std::move(hooks))
{
    // The window steps aside once the preview shows, which may take the bridge's answer.
    connect(&m_controller, &Controller::sessionChanged, this, [this](Session session) {
        if (m_previewing && session != Session::None)
            m_view->hide();
    });
    // The preview ended (a key, `stop`, Home Assistant), shown or not: the window comes back.
    connect(&m_controller, &Controller::sessionDecided, this, [this](Session session) {
        if (m_previewing && session == Session::None) {
            m_previewing = false;
            if (!m_controller.stopping())
                show();
        }
    });
}

void SettingsWindow::setBridgePresent(bool present)
{
    m_bridgePresent = present;
    if (m_model)
        m_model->setBridgePresent(present);
}

void SettingsWindow::show()
{
    m_view->showFullScreen();
    m_view->raise();
    m_view->requestActivate();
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
    engine.addImageProvider(QStringLiteral("icon"), new IconImages);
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
        show();
        return true;
    }
    m_model
        = std::make_unique<SettingsController>(m_controller, m_store, m_immich, m_updates, m_hooks);
    m_model->setBridgePresent(m_bridgePresent);
    // Closing from inside a key handler of the view: the view goes once the handler is done.
    connect(m_model.get(), &SettingsController::closeRequested, this, &SettingsWindow::close,
        Qt::QueuedConnection);
    connect(m_model.get(), &SettingsController::previewStarted, this, [this] {
        m_previewing = true;
        if (m_controller.shown() != Session::None)
            m_view->hide();
    });
    m_view = new QQuickView;
    // Plasma's icons also when the service runs without Plasma's platform theme, which names no
    // icon theme (or only hicolor) and may not search the system's icon folders.
    QStringList paths = QIcon::themeSearchPaths();
    paths += QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("icons"),
        QStandardPaths::LocateDirectory);
    paths.removeDuplicates();
    QIcon::setThemeSearchPaths(paths);
    if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("hicolor"))
        QIcon::setThemeName(QStringLiteral("breeze-dark"));
    QIcon::setFallbackThemeName(QStringLiteral("breeze"));
    m_view->engine()->addImageProvider(QStringLiteral("icon"), new IconImages);
    if (m_hooks.thumbnails)
        m_view->engine()->addImageProvider(
            QStringLiteral("scenery"), m_hooks.thumbnails->provider());
    m_view->setTitle(QStringLiteral("Ambient settings"));
    m_view->setColor(QColor(0x14, 0x18, 0x1f));
    m_view->setResizeMode(QQuickView::SizeRootObjectToView);
    m_view->setInitialProperties(
        { { QStringLiteral("settings"), QVariant::fromValue(m_model.get()) } });
    m_view->setSource(QUrl(kSettingsUrl));
    show();
    qCInfo(lcSettingsView) << "settings shown";
    Q_EMIT openChanged(true);
    return true;
}

bool SettingsWindow::grab(const QString &file)
{
    return m_view && m_view->grabWindow().save(file);
}

QStringList SettingsWindow::screenshots(const QString &directory)
{
    QStringList written;
    if (!open() || !QDir().mkpath(directory))
        return written;
    m_view->showNormal();
    m_view->setGeometry(0, 0, 1920, 1080);
    SettingsController &model = *m_model;
    const auto shot = [&](const QString &name) {
        // Long enough for the focus and switch animations to end.
        QEventLoop settle;
        QTimer::singleShot(400, &settle, &QEventLoop::quit);
        settle.exec();
        const QString file = QStringLiteral("%1/%2-%3.png")
                                 .arg(directory)
                                 .arg(written.size() + 1, 2, 10, QLatin1Char('0'))
                                 .arg(name);
        if (grab(file))
            written.append(file);
    };
    // The sections column on each section, then one page of every kind.
    for (int section = 0; section < model.sections().size(); ++section) {
        shot(QStringLiteral("section-%1")
                .arg(model.sections()
                        .at(section)
                        .toMap()
                        .value(QStringLiteral("title"))
                        .toString()
                        .toLower()
                        .replace(u' ', u'-')));
        model.key(Qt::Key_Down);
    }
    const auto page = [&](const char *key, std::initializer_list<int> keys, const char *name) {
        model.locate(QString::fromLatin1(key));
        for (const int pressed : keys)
            model.key(pressed);
        shot(QString::fromLatin1(name));
    };
    page("show_clock", { }, "rows-on-screen");
    page("style", { Qt::Key_Return }, "style-choices");
    page("interval", { }, "rows-pictures");
    page("taken_after", { Qt::Key_Return, Qt::Key_Down, Qt::Key_Return }, "date-entry");
    page("taken_after", { Qt::Key_Return, Qt::Key_Down, Qt::Key_Return, Qt::Key_Down },
        "date-entry-buttons");
    page("immich_key", { Qt::Key_Return }, "key-entry");
    page("immich_server", { }, "rows-immich");
    page("music_players", { Qt::Key_Return }, "list");
    page("auto_update", { }, "rows-advanced");
    page("reset_all", { Qt::Key_Return }, "reset-confirm");
    model.locate(QStringLiteral("preview"));
    model.key(Qt::Key_Escape);
    return written;
}

void SettingsWindow::close()
{
    if (!m_view)
        return;
    const bool waiting = m_previewing && m_controller.shown() == Session::None;
    delete m_view;
    m_view = nullptr;
    m_previewing = false;
    m_model.reset();
    // A preview the bridge has not answered yet: the person left, so it does not appear later.
    if (waiting)
        m_controller.endByInput();
    qCInfo(lcSettingsView) << "settings closed";
    Q_EMIT openChanged(false);
}

} // namespace ambient
