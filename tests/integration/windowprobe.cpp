// What a person at the television does and sees, for the end-to-end test: a Qt platform plugin that
// Qt loads into the real, unchanged service (QT_QPA_GENERIC_PLUGINS=windowprobe:SOCKET). It presses
// keys in the settings window and says what its items show and where. It is never installed.
//
// One JSON object each way for every connection to SOCKET: {"keys": [Qt::Key, ...], "grab": FILE},
// both optional, is answered with {"focus": bool, "width": n, "height": n, "items": [...]}, or with
// {} while there is no such window. An item is listed when it is visible and has a name or a text:
// its objectName, the name of the closest item above it that has one ("in"), its place in the
// window, its text, and whether Qt Quick cut that text off with an ellipsis ("ellipsis").
#include <QGenericPlugin>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQuickItem>
#include <QQuickWindow>

using namespace Qt::StringLiterals;

namespace {

QQuickWindow *settingsWindow()
{
    for (QWindow *window : QGuiApplication::topLevelWindows()) {
        if (window->title() == u"Ambient settings"_s && window->isVisible())
            return qobject_cast<QQuickWindow *>(window);
    }
    return nullptr;
}

void describe(const QQuickItem *item, const QString &in, QJsonArray &items)
{
    if (!item->isVisible())
        return;
    const QString name = item->objectName();
    const QString text = item->property("text").toString();
    if (!name.isEmpty() || !text.isEmpty()) {
        const QRectF place = item->mapRectToScene(item->boundingRect());
        const bool ellipsis = item->property("truncated").toBool()
            && item->property("elide").toInt() == Qt::ElideRight;
        items.append(QJsonObject { { u"name"_s, name }, { u"in"_s, in }, { u"text"_s, text },
            { u"ellipsis"_s, ellipsis }, { u"x"_s, place.x() }, { u"y"_s, place.y() },
            { u"width"_s, place.width() }, { u"height"_s, place.height() } });
    }
    for (const QQuickItem *child : item->childItems())
        describe(child, name.isEmpty() ? in : name, items);
}

QJsonObject answer(const QJsonObject &request)
{
    QQuickWindow *window = settingsWindow();
    if (!window)
        return { };
    for (const QJsonValue &key : request[u"keys"_s].toArray()) {
        for (const QEvent::Type type : { QEvent::KeyPress, QEvent::KeyRelease }) {
            QKeyEvent event(type, key.toInt(), Qt::NoModifier);
            QCoreApplication::sendEvent(window, &event);
        }
    }
    const QString file = request[u"grab"_s].toString();
    if (!file.isEmpty())
        window->grabWindow().save(file);
    QJsonArray items;
    describe(window->contentItem(), { }, items);
    return { { u"focus"_s, window->activeFocusItem() != nullptr }, { u"width"_s, window->width() },
        { u"height"_s, window->height() }, { u"items"_s, items } };
}

} // namespace

class WindowProbe : public QGenericPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "windowprobe.json")

public:
    QObject *create(const QString &, const QString &socket) override
    {
        auto *server = new QLocalServer(this);
        connect(server, &QLocalServer::newConnection, this, [server] {
            QLocalSocket *client = server->nextPendingConnection();
            connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
            connect(client, &QLocalSocket::readyRead, client, [client] {
                if (!client->canReadLine())
                    return;
                const QJsonObject said
                    = answer(QJsonDocument::fromJson(client->readLine()).object());
                client->write(QJsonDocument(said).toJson(QJsonDocument::Compact) + '\n');
                client->disconnectFromServer();
            });
        });
        if (!server->listen(socket))
            qFatal("windowprobe: %s", qPrintable(server->errorString()));
        return server;
    }
};

#include "windowprobe.moc"
