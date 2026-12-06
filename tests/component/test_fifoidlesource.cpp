// The test hook PLASMA_AMBIENT_IDLE_FIFO (built with AMBIENT_TEST_HOOKS only).
#include "fifoidlesource.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace ambient;
using namespace Qt::StringLiterals;

class TestFifoIdleSource : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void linesSetIdleness()
    {
        QTemporaryDir dir;
        const QByteArray path = QFile::encodeName(dir.filePath(u"idle"_s));
        QCOMPARE(::mkfifo(path.constData(), 0600), 0);
        FifoIdleSource fifo(QString::fromUtf8(path));
        IdleSource &source = fifo; // as the service sees it
        QVERIFY(source.available());
        QVERIFY(!source.idle());
        source.watch(std::chrono::seconds(30), IdleMode::InputOnly); // ignored
        QSignalSpy changes(&source, &IdleSource::idleChanged);

        const int writer = ::open(path.constData(), O_WRONLY | O_CLOEXEC);
        QVERIFY(writer >= 0);
        const auto send = [writer](const QByteArray &text) {
            QCOMPARE(::write(writer, text.constData(), size_t(text.size())), text.size());
        };
        // Unknown lines and repeats change nothing; a line can arrive in parts.
        send("hello\nidle\nidle\nact");
        QTRY_COMPARE(changes.size(), 1);
        QCOMPARE(changes.at(0).at(0).toBool(), true);
        QVERIFY(source.idle());
        send("ive\n");
        QTRY_COMPARE(changes.size(), 2);
        QCOMPARE(changes.at(1).at(0).toBool(), false);
        QVERIFY(!source.idle());
        ::close(writer);
    }

    void missingFifoIsUnavailable()
    {
        QTest::ignoreMessage(QtWarningMsg, "PLASMA_AMBIENT_IDLE_FIFO cannot be opened");
        const FifoIdleSource source(u"/nonexistent/plasma-ambient-idle"_s);
        QVERIFY(!source.available());
        QVERIFY(!source.idle());
    }
};

QTEST_GUILESS_MAIN(TestFifoIdleSource)
#include "test_fifoidlesource.moc"
