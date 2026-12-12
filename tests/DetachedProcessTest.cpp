#include "platform/RuntimePlatform.h"
#include <QtTest>

class DetachedProcessTest : public QObject {
    Q_OBJECT
private slots:
    void trackedChildFinishesAfterDetachedHelper() {
#ifdef Q_OS_LINUX
        QProcess helper;
        helper.setProgram(QStringLiteral("/bin/sleep"));
        helper.setArguments({QStringLiteral("0.05")});
        RuntimePlatform::prepareDetachedHelper(helper);
        QVERIFY(helper.startDetached());

        QProcess child;
        QSignalSpy finished(&child, &QProcess::finished);
        child.start(QStringLiteral("/bin/sleep"), {QStringLiteral("0.05")});
        QVERIFY(child.waitForStarted(1000));
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 3000);
        QCOMPARE(child.exitCode(), 0);
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
#else
        QSKIP("Handheld process compatibility requires Linux");
#endif
    }
};
QTEST_GUILESS_MAIN(DetachedProcessTest)
#include "DetachedProcessTest.moc"
