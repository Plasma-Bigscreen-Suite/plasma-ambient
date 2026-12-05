#include "app.h"
#include "controller.h"
#include "dbusendpoint.h"

#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusVariant>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

const QString service = u"org.bigscreen.Ambient"_s;
const QString path = u"/org/bigscreen/Ambient"_s;

// A second connection to the private bus, so calls really travel over the bus.
QDBusConnection client()
{
    return QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"client"_s);
}

QVariant busProperty(const QString &name)
{
    QDBusMessage call = QDBusMessage::createMethodCall(
        service, path, u"org.freedesktop.DBus.Properties"_s, u"Get"_s);
    call << service << name;
    const QDBusMessage reply = client().call(call, QDBus::BlockWithGui);
    return reply.arguments().value(0).value<QDBusVariant>().variant();
}

QJsonObject execute(const QString &request)
{
    QDBusMessage call = QDBusMessage::createMethodCall(service, path, service, u"Execute"_s);
    call << request;
    const QDBusMessage reply = client().call(call, QDBus::BlockWithGui);
    return QJsonDocument::fromJson(reply.arguments().value(0).toString().toUtf8()).object();
}

} // namespace

class PropertiesWatcher : public QObject {
    Q_OBJECT
public:
    QList<QVariantMap> changes;
    int stateSignals = 0;
public Q_SLOTS:
    void onProperties(const QString &, const QVariantMap &changed, const QStringList &)
    {
        changes.append(changed);
    }
    void onState() { ++stateSignals; }
};

class TestDBusEndpoint : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void ownsNameAndSecondInstanceExits()
    {
        QTemporaryDir temp;
        App first(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QCOMPARE(first.start(), kExitOk);
        QVERIFY(client().interface()->isServiceRegistered(service));
        QDBusConnection other
            = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"second"_s);
        App second(temp.path(), temp.filePath(u"cache"_s), other);
        QCOMPARE(second.start(), kExitAlreadyRunning);
        QDBusConnection::disconnectFromBus(u"second"_s);
    }

    void pathAlreadyTakenFails()
    {
        QTemporaryDir temp;
        QObject squatter;
        QVERIFY(QDBusConnection::sessionBus().registerObject(path, &squatter));
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QCOMPARE(app.start(), kExitAlreadyRunning);
        QDBusConnection::sessionBus().unregisterObject(path);
    }

    void propertiesProtocolVersionState()
    {
        QTemporaryDir temp;
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QCOMPARE(app.start(), kExitOk);
        QCOMPARE(busProperty(u"Protocol"_s).toUInt(), 1u);
        QCOMPARE(busProperty(u"Version"_s).toString(), QStringLiteral(AMBIENT_VERSION));
        QCOMPARE(busProperty(u"State"_s).toString(), u"idle"_s);
    }

    void propertiesChangedOnStateChange()
    {
        QTemporaryDir temp;
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QCOMPARE(app.start(), kExitOk);
        PropertiesWatcher watcher;
        QVERIFY(client().connect(service, path, u"org.freedesktop.DBus.Properties"_s,
            u"PropertiesChanged"_s, &watcher,
            SLOT(onProperties(QString, QVariantMap, QStringList))));
        QVERIFY(
            client().connect(service, path, service, u"StateChanged"_s, &watcher, SLOT(onState())));
        QVERIFY(execute(u"{\"id\":\"a\",\"command\":\"start\"}"_s).value(u"ok"_s).toBool());
        QTRY_COMPARE_WITH_TIMEOUT(watcher.changes.size(), 1, 5000);
        QCOMPARE(watcher.changes.first(), (QVariantMap { { u"State"_s, u"active"_s } }));
        QTRY_COMPARE_WITH_TIMEOUT(watcher.stateSignals, 1, 5000);
        QCOMPARE(busProperty(u"State"_s).toString(), u"active"_s);
        execute(u"{\"id\":\"b\",\"command\":\"stop\"}"_s);
        QTRY_COMPARE_WITH_TIMEOUT(watcher.changes.size(), 2, 5000);
    }

    void executeOverTheBus()
    {
        QTemporaryDir temp;
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QCOMPARE(app.start(), kExitOk);
        const QJsonObject reply = execute(u"{\"id\":\"s1\",\"command\":\"get_state\"}"_s);
        QCOMPARE(reply.value(u"id"_s).toString(), u"s1"_s);
        QCOMPARE(
            reply.value(u"result"_s).toObject().value(u"component"_s).toString(), u"ambient"_s);
        QCOMPARE(app.controller().state(), u"idle"_s);
    }

    void openSettingsIsOnTheLocalInterfaceOnly()
    {
        QTemporaryDir temp;
        App app(temp.path(), temp.filePath(u"cache"_s), QDBusConnection::sessionBus());
        QCOMPARE(app.start(), kExitOk);
        QSignalSpy open(&app.endpoint(), &DBusEndpoint::openSettingsRequested);
        // Qt warns three times about a call to a member the interface does not have.
        for (int i = 0; i < 3; ++i)
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"no slot|find slot"_s));
        const QDBusMessage wrong = client().call(
            QDBusMessage::createMethodCall(service, path, service, u"OpenSettings"_s),
            QDBus::BlockWithGui);
        QCOMPARE(wrong.type(), QDBusMessage::ErrorMessage);
        const QDBusMessage right
            = client().call(QDBusMessage::createMethodCall(
                                service, path, u"org.bigscreen.Ambient.Local"_s, u"OpenSettings"_s),
                QDBus::BlockWithGui);
        QCOMPARE(right.type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE_WITH_TIMEOUT(open.size(), 1, 5000);
    }
};

QTEST_MAIN(TestDBusEndpoint)
#include "test_dbusendpoint.moc"
