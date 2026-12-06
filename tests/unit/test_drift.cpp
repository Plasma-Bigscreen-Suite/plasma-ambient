#include "drift.h"

#include <QTest>

using namespace ambient;

class TestDrift : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void staysWithinTheAmplitude()
    {
        double minX = 0, maxX = 0, minY = 0, maxY = 0;
        for (qint64 t = 0; t < 4620; t += 7) {
            const QPointF p = driftOffset(t, 12);
            QVERIFY(qAbs(p.x()) <= 12 && qAbs(p.y()) <= 12);
            minX = qMin(minX, p.x());
            maxX = qMax(maxX, p.x());
            minY = qMin(minY, p.y());
            maxY = qMax(maxY, p.y());
        }
        // It really covers the square.
        QVERIFY(minX < -11.5 && maxX > 11.5 && minY < -11.5 && maxY > 11.5);
    }

    void movesSlowly()
    {
        for (qint64 t = 0; t < 4620; t += 60) {
            const QPointF step = driftOffset(t + 60, 12) - driftOffset(t, 12);
            QVERIFY(qAbs(step.x()) < 12 && qAbs(step.y()) < 8);
        }
    }

    void repeatsEveryCycleAndHandlesAnyTime()
    {
        QCOMPARE(driftOffset(0, 10), QPointF(0, 0));
        QCOMPARE(driftOffset(4620, 10), driftOffset(0, 10));
        QCOMPARE(driftOffset(1'700'000'123, 10), driftOffset(1'700'000'123 % 4620, 10));
        QCOMPARE(driftOffset(-1, 10), driftOffset(4619, 10));
        QCOMPARE(driftOffset(105, 0), QPointF(0, 0));
    }
};

QTEST_GUILESS_MAIN(TestDrift)
#include "test_drift.moc"
