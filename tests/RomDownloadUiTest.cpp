#include <QTest>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>

class RomDownloadUiTest : public QObject {
    Q_OBJECT
private slots:
    void rendersProgressAtHandheldAndDesktopSizes() {
        QQmlEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors) warnings.append(error.toString());
        });
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(
            TATER_TUBE_TEST_APP_ROOT "/modules/retro/views/RomDownloadScreen.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        auto *panel = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(panel);
        panel->setProperty("gameTitle", "SUPER MARIO 64 (USA)");
        panel->setProperty("downloading", true);
        panel->setProperty("total", 64 * 1024 * 1024);
        QCOMPARE(panel->property("phase").toString(), "DIALING...");
        panel->setProperty("received", 24 * 1024 * 1024);
        QCOMPARE(panel->property("phase").toString(), "DOWNLOADING");
        panel->setProperty("speed", 2 * 1024 * 1024);
        QCOMPARE(panel->property("fraction").toDouble(), 0.375);
        QCOMPARE(panel->property("remaining").toString(), "0:20 LEFT");
        auto *disk = panel->findChild<QQuickItem *>("transferDisk");
        QVERIFY(disk);
        QQuickWindow window;
        window.setColor(QColor("#101619"));
        panel->setParentItem(window.contentItem());
        for (const QSize size : {QSize(640, 480), QSize(1280, 800)}) {
            window.resize(size);
            const qreal unit = size.height() / 100.;
            panel->setSize(QSizeF(unit * 108.5, unit * 63));
            panel->setPosition(QPointF((size.width()-panel->width())/2, unit*18.5));
            panel->setProperty("frame", 0);
            const qreal startX = disk->x();
            panel->setProperty("frame", 8);
            QVERIFY(disk->x() > startX);
            window.show();
            QTest::qWait(100);
            const auto frame = window.grabWindow();
            QVERIFY(!frame.isNull());
            if (size.width() == 640 && !qEnvironmentVariable("TATER_DOWNLOAD_PREVIEW").isEmpty())
                QVERIFY(frame.save(qEnvironmentVariable("TATER_DOWNLOAD_PREVIEW")));
        }
        const auto hasText = [panel](const QString &text) {
            for (const auto *child : panel->findChildren<QQuickItem *>()) {
                if (child->property("text").toString() == text) return true;
            }
            return false;
        };
        panel->setProperty("total", 0);
        QVERIFY(panel->property("remaining").toString().isEmpty());
        QVERIFY(hasText("24.0 MB RECEIVED"));
        panel->setProperty("total", 64 * 1024 * 1024);
        panel->setProperty("speed", 1024);
        QCOMPARE(panel->property("remaining").toString(), "11:22:40 LEFT");
        panel->setProperty("downloading", false);
        panel->setProperty("speed", 0);
        panel->setProperty("setupPhase", "DOWNLOADING PORT ENGINE");
        QVERIFY(hasText("DOWNLOADING PORT ENGINE"));
        QVERIFY(hasText("24.0 MB / 64.0 MB"));
        panel->setProperty("setupPhase", "EXTRACTING GAME DATA");
        panel->setProperty("received", 51);
        panel->setProperty("total", 100);
        QVERIFY(hasText("51%"));
        QVERIFY(hasText("COPYING MAPS FROM YOUR DISC"));
        panel->setProperty("setupPhase", "");
        panel->setProperty("total", 0);
        QVERIFY(hasText("PREPARING YOUR GAME"));
        QCOMPARE(panel->property("fraction").toDouble(), 0.0);
        panel->setProperty("total", 10);
        panel->setProperty("received", 20);
        QCOMPARE(panel->property("fraction").toDouble(), 1.0);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }
};
QTEST_MAIN(RomDownloadUiTest)
#include "RomDownloadUiTest.moc"
