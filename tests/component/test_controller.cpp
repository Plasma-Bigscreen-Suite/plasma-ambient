#include "controller.h"
#include "settingsstore.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

namespace {

QJsonObject call(Controller &controller, const QJsonObject &request)
{
    return QJsonDocument::fromJson(
        controller.execute(QJsonDocument(request).toJson(QJsonDocument::Compact)))
        .object();
}

int counter = 0;

MediaItem scenicItem()
{
    MediaItem item;
    item.key = u"commons-1"_s;
    return item;
}

QJsonObject command(Controller &controller, const QString &name, QJsonObject arguments = { })
{
    arguments.insert(u"id"_s, u"r%1"_s.arg(++counter));
    arguments.insert(u"command"_s, name);
    return call(controller, arguments);
}

QString errorOf(const QJsonObject &reply)
{
    return reply.value(u"error"_s).toObject().value(u"code"_s).toString();
}

struct Fixture {
    QTemporaryDir temp;
    SettingsStore store { temp.filePath(u"config"_s) };
    Controller controller { store, u"1.2.3"_s };
};

} // namespace

class TestController : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void startMakesActiveAndEmitsOnce()
    {
        Fixture f;
        QSignalSpy changed(&f.controller, &Controller::stateChanged);
        QSignalSpy property(&f.controller, &Controller::statePropertyChanged);
        QSignalSpy session(&f.controller, &Controller::sessionChanged);
        QCOMPARE(f.controller.state(), u"idle"_s);
        QVERIFY(command(f.controller, u"start"_s, { { u"reason"_s, u"remote"_s } })
                .value(u"ok"_s)
                .toBool());
        QCOMPARE(f.controller.state(), u"active"_s);
        QCOMPARE(f.controller.session(), Session::Manual);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(property.size(), 1);
        QCOMPARE(property.first().first().toString(), u"active"_s);
        QCOMPARE(session.size(), 1);
        QVERIFY(command(f.controller, u"start"_s).value(u"ok"_s).toBool());
        QCOMPARE(changed.size(), 1);
    }

    void stopReturnsToIdle()
    {
        Fixture f;
        command(f.controller, u"start"_s);
        f.controller.setCurrent(scenicItem());
        QVERIFY(!f.controller.getState().value(u"current"_s).isNull());
        QSignalSpy property(&f.controller, &Controller::statePropertyChanged);
        QCOMPARE(command(f.controller, u"stop"_s).value(u"result"_s).toObject(), QJsonObject { });
        QCOMPARE(f.controller.state(), u"idle"_s);
        QVERIFY(f.controller.getState().value(u"current"_s).isNull());
        QCOMPARE(property.size(), 1);
        QVERIFY(command(f.controller, u"stop"_s).value(u"ok"_s).toBool());
        QCOMPARE(property.size(), 1);
    }

    void nextWhileIdleIsNotReady()
    {
        Fixture f;
        QSignalSpy next(&f.controller, &Controller::nextRequested);
        QCOMPARE(errorOf(command(f.controller, u"next"_s)), u"not_ready"_s);
        command(f.controller, u"start"_s);
        QVERIFY(command(f.controller, u"next"_s).value(u"ok"_s).toBool());
        QCOMPARE(next.size(), 1);
    }

    void startWhileLockedIsLocked()
    {
        Fixture f;
        command(f.controller, u"start"_s);
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.locked = true; });
        QCOMPARE(f.controller.state(), u"idle"_s);
        QCOMPARE(errorOf(command(f.controller, u"start"_s)), u"locked"_s);
        QCOMPARE(f.controller.state(), u"idle"_s);
        QVERIFY(f.controller.inputs().locked);
    }

    void inputEndsTheSessionAndNeedsAFreshIdle()
    {
        Fixture f;
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
        QCOMPARE(f.controller.session(), Session::Idle);
        f.controller.endByInput();
        QCOMPARE(f.controller.session(), Session::None);
        QVERIFY(!f.controller.inputs().idle);
    }

    void blockedStartIsLoggedOncePerReason()
    {
        Fixture f;
        static QStringList logged;
        logged.clear();
        const auto previous
            = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &,
                                         const QString &message) { logged.append(message); });
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.enabled = false; });
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.enabled = true; });
        f.controller.endByInput();
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.inhibited = true; });
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
        qInstallMessageHandler(previous);
        QCOMPARE(
            logged, (QStringList { u"not starting: disabled"_s, u"not starting: inhibited"_s }));
        QCOMPARE(f.controller.session(), Session::None);
    }

    void repeatedIdReturnsFirstReplyAndDoesNothing()
    {
        Fixture f;
        const QJsonObject start { { u"id"_s, u"same"_s }, { u"command"_s, u"start"_s } };
        const QJsonObject first = call(f.controller, start);
        command(f.controller, u"stop"_s);
        QCOMPARE(call(f.controller, start), first);
        QCOMPARE(f.controller.state(), u"idle"_s);
        const QJsonObject bad { { u"id"_s, u"bad"_s }, { u"command"_s, u"dance"_s } };
        QCOMPARE(call(f.controller, bad), call(f.controller, bad));
    }

    void unknownCommandUnsupported()
    {
        Fixture f;
        QCOMPARE(errorOf(command(f.controller, u"dance"_s)), u"unsupported"_s);
    }

    void unknownArgumentInvalid()
    {
        Fixture f;
        QCOMPARE(errorOf(command(f.controller, u"stop"_s, { { u"now"_s, true } })),
            u"invalid_request"_s);
        QCOMPARE(errorOf(command(f.controller, u"configure"_s, { { u"motion"_s, u"fast"_s } })),
            u"invalid_request"_s);
    }

    void oversizedRequestInvalid()
    {
        Fixture f;
        const QJsonObject reply = call(f.controller,
            { { u"id"_s, u"big"_s }, { u"command"_s, u"get_state"_s },
                { u"pad"_s, QString(17000, u'x') } });
        QCOMPARE(errorOf(reply), u"invalid_request"_s);
        QCOMPARE(reply.value(u"id"_s).toString(), QString());
    }

    void replyWithoutIdHasEmptyId()
    {
        Fixture f;
        const QJsonObject reply = QJsonDocument::fromJson(f.controller.execute("[1]")).object();
        QCOMPARE(reply.value(u"id"_s).toString(), QString());
        QCOMPARE(errorOf(reply), u"invalid_request"_s);
    }

    void configurePersistsAndReturnsContractKeys()
    {
        Fixture f;
        QSignalSpy settings(&f.controller, &Controller::settingsChanged);
        QSignalSpy changed(&f.controller, &Controller::stateChanged);
        const QJsonObject reply = command(
            f.controller, u"configure"_s, { { u"interval"_s, 90 }, { u"motion"_s, u"reduced"_s } });
        QVERIFY(reply.value(u"ok"_s).toBool());
        const QJsonObject result = reply.value(u"result"_s).toObject();
        QCOMPARE(result, f.controller.settings().configurable());
        QCOMPARE(result.value(u"interval"_s).toInt(), 90);
        QCOMPARE(result.value(u"motion"_s).toString(), u"reduced"_s);
        QVERIFY(!result.contains(u"music_players"_s));
        QCOMPARE(settings.size(), 1);
        QCOMPARE(changed.size(), 1);
        SettingsStore again(f.store.directory());
        QCOMPARE(again.load({ u"all"_s }).interval(), 90);

        // The same values again change nothing.
        QVERIFY(command(f.controller, u"configure"_s, { { u"interval"_s, 90 } })
                .value(u"ok"_s)
                .toBool());
        QCOMPARE(settings.size(), 1);
        QCOMPARE(changed.size(), 1);
    }

    void configureDisabledEndsAnIdleSession()
    {
        Fixture f;
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
        QCOMPARE(f.controller.session(), Session::Idle);
        command(f.controller, u"configure"_s, { { u"enabled"_s, false } });
        QCOMPARE(f.controller.session(), Session::None);
        QVERIFY(!f.controller.inputs().enabled);
    }

    void configureUnknownCollectionNotFound()
    {
        Fixture f;
        QCOMPARE(
            errorOf(command(f.controller, u"configure"_s, { { u"collection"_s, u"deserts"_s } })),
            u"not_found"_s);
        QVERIFY(command(f.controller, u"configure"_s, { { u"collection"_s, u"space"_s } })
                .value(u"ok"_s)
                .toBool());
    }

    void configureImmichNeedsTheServer()
    {
        Fixture f;
        QCOMPARE(errorOf(command(f.controller, u"configure"_s, { { u"source"_s, u"immich"_s } })),
            u"not_ready"_s);
        f.controller.setImmichStatus(true, false);
        QVERIFY(command(f.controller, u"configure"_s, { { u"source"_s, u"immich"_s } })
                .value(u"ok"_s)
                .toBool());
        const QJsonObject immich = f.controller.getState().value(u"immich"_s).toObject();
        QCOMPARE(immich.value(u"configured"_s).toBool(), true);
        QCOMPARE(immich.value(u"connected"_s).toBool(), false);
    }

    void configureThatCannotSaveIsInternal()
    {
        QTemporaryDir temp;
        QVERIFY(QFile(temp.filePath(u"file"_s)).open(QIODevice::WriteOnly));
        SettingsStore store(temp.filePath(u"file/config"_s));
        Controller controller(store, u"1.2.3"_s);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"cannot create"_s));
        QCOMPARE(
            errorOf(command(controller, u"configure"_s, { { u"interval"_s, 90 } })), u"internal"_s);
        QCOMPARE(controller.settings().interval(), Settings().interval());
    }

    void corruptSettingsAreReported()
    {
        QTemporaryDir temp;
        QFile file(temp.filePath(u"settings.json"_s));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("nope");
        file.close();
        SettingsStore store(temp.path());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"not a JSON object"_s));
        Controller controller(store, u"1.2.3"_s);
        QCOMPARE(controller.settings(), Settings());
    }

    void getStateNeverFails()
    {
        Fixture f;
        const QJsonObject reply = command(f.controller, u"get_state"_s);
        QVERIFY(reply.value(u"ok"_s).toBool());
        const QJsonObject state = reply.value(u"result"_s).toObject();
        QCOMPARE(state.value(u"version"_s).toString(), u"1.2.3"_s);
        QCOMPARE(f.controller.version(), u"1.2.3"_s);
        QCOMPARE(state.value(u"ready"_s).toBool(), true);
        QCOMPARE(state.value(u"capabilities"_s).toArray().size(), 5);
        QCOMPARE(state.value(u"collections"_s).toArray().size(), scenicCollections().size());
        f.controller.updateInputs([](PolicyInputs &inputs) { inputs.locked = true; });
        QVERIFY(command(f.controller, u"get_state"_s).value(u"ok"_s).toBool());
    }

    void stateChangedOnlyOnRealChange()
    {
        Fixture f;
        QSignalSpy changed(&f.controller, &Controller::stateChanged);
        command(f.controller, u"get_state"_s);
        f.controller.setImmichStatus(false, false);
        f.controller.setCurrent(std::nullopt);
        QCOMPARE(changed.size(), 0);
        f.controller.setImmichStatus(true, true);
        QCOMPARE(changed.size(), 1);
        f.controller.setCurrent(scenicItem());
        QCOMPARE(changed.size(), 2);
    }
};

QTEST_GUILESS_MAIN(TestController)
#include "test_controller.moc"
