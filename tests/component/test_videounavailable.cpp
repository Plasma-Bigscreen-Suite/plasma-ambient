// The view where Qt Multimedia cannot be found. A process of its own: once a QML module is loaded
// in a process, every engine of that process finds it.
#include "ambientwindow.h"
#include "controller.h"
#include "fakeclock.h"
#include "settingsstore.h"
#include "testrandom.h"
#include "viewbridge.h"

#include <QDir>
#include <QLibraryInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace ambient;
using namespace Qt::StringLiterals;

class TestVideoUnavailable : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void loaderFailureDisablesVideo()
    {
        // Every QML module of this Qt but Qt Multimedia.
        QTemporaryDir imports;
        const QDir system(QLibraryInfo::path(QLibraryInfo::QmlImportsPath));
        for (const QString &entry : system.entryList(QDir::AllEntries | QDir::NoDotAndDotDot)) {
            if (entry != u"QtMultimedia"_s)
                QVERIFY(QFile::link(system.filePath(entry), imports.filePath(entry)));
        }
        QTemporaryDir temp;
        SettingsStore store(temp.path());
        Controller controller(store, u"1.0.0"_s);
        fake::FakeClock clock;
        ViewBridge bridge(clock, ambient::test::fixed(0.5));
        AmbientWindow window(controller, bridge);
        window.setImportPaths({ imports.path() });
        QSignalSpy unavailable(&bridge, &ViewBridge::videoUnavailable);
        QSignalSpy failed(&bridge, &ViewBridge::pictureFailed);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"VideoLayer.qml"_s));
        QTest::ignoreMessage(QtWarningMsg, "Qt Multimedia is not available; videos are skipped");
        controller.updateInputs([](PolicyInputs &inputs) { inputs.idle = true; });
        QTRY_VERIFY(window.exposed());
        QCOMPARE(unavailable.size(), 1);
        MediaItem clip;
        clip.key = u"immich-1"_s;
        clip.kind = u"video"_s;
        clip.size = QSize(64, 36);
        bridge.showPicture(u"/nonexistent/clip.mp4"_s, clip);
        QVERIFY(bridge.video());
        QTRY_COMPARE(failed.size(), 1);
    }
};

QTEST_MAIN(TestVideoUnavailable)
#include "test_videounavailable.moc"
