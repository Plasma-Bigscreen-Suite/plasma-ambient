#include "settingswindow.h"

#include "controller.h"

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

ThemeIconProvider::ThemeIconProvider() : QQuickImageProvider(QQuickImageProvider::Image) { }

QImage ThemeIconProvider::requestImage(const QString &id, QSize *size, const QSize &requested)
{
    const QSize wanted = requested.isEmpty() ? QSize(48, 48) : requested;
    const QString name = id.section(u'/', 0, 0);
    // A theme without the icon, or without an SVG engine, gives a null image: the letter shows.
    QImage image = QIcon::fromTheme(name).pixmap(wanted).toImage();
    if (image.isNull()) {
        image = QImage(wanted, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0x5e, 0xa2, 0xff));
        painter.drawRoundedRect(image.rect(), wanted.width() / 4.0, wanted.height() / 4.0);
        QFont font = painter.font();
        font.setPixelSize(wanted.height() * 3 / 5);
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(Qt::white);
        painter.drawText(image.rect(), Qt::AlignCenter, id.section(u'/', 1, 1));
    }
    *size = image.size();
    return image;
}

namespace {

} // namespace

SettingsWindow::SettingsWindow(Controller &controller, SettingsStore &store, ImmichClient &immich,
    SettingsHooks hooks, QObject *parent)
    : QObject(parent), m_controller(controller), m_store(store), m_immich(immich),
      m_hooks(std::move(hooks))
{
    // The preview ended (a key, `stop`, Home Assistant): the window comes back.
    connect(&m_controller, &Controller::sessionChanged, this, [this](Session session) {
        if (m_previewing && session == Session::None) {
            m_previewing = false;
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
    engine.addImageProvider(QStringLiteral("themeicon"), new ThemeIconProvider);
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
    m_model = std::make_unique<SettingsController>(m_controller, m_store, m_immich, m_hooks);
    m_model->setBridgePresent(m_bridgePresent);
    // Closing from inside a key handler of the view: the view goes once the handler is done.
    connect(m_model.get(), &SettingsController::closeRequested, this, &SettingsWindow::close,
        Qt::QueuedConnection);
    connect(m_model.get(), &SettingsController::previewStarted, this, [this] {
        m_previewing = true;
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
    m_view->engine()->addImageProvider(QStringLiteral("themeicon"), new ThemeIconProvider);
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
    // Every section, focused on its first row, then the sections column.
    for (int section = 0; section < model.sections().size(); ++section) {
        model.selectSection(section);
        shot(QStringLiteral("section-%1")
                .arg(model.sections()
                        .at(section)
                        .toMap()
                        .value(QStringLiteral("label"))
                        .toString()
                        .toLower()
                        .replace(u' ', u'-')));
    }
    model.back();
    shot(QStringLiteral("sections-focused"));
    model.enterRows();
    // A choice page, a number page, a text entry, a secret entry and a confirmation.
    for (const char *key : { "style", "interval", "taken_after", "immich_key", "reset_all" }) {
        model.activate(model.locate(QString::fromLatin1(key)));
        if (model.area() == QLatin1String("page") && model.picker() == QLatin1String("taken_after"))
            model.togglePicked(0); // "Change…" opens the text entry
        shot(QStringLiteral("page-%1").arg(QString::fromLatin1(key).replace(u'_', u'-')));
        model.back();
    }
    model.selectSection(0);
    return written;
}

void SettingsWindow::close()
{
    if (!m_view)
        return;
    delete m_view;
    m_view = nullptr;
    m_previewing = false;
    m_model.reset();
    qCInfo(lcSettingsView) << "settings closed";
    Q_EMIT openChanged(false);
}

} // namespace ambient
