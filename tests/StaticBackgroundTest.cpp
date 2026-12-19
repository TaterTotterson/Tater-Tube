#include "ui/StaticBackgroundProvider.h"
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

class StaticBackgroundTest : public QObject {
    Q_OBJECT
private slots:
    void cachedTilesAreOpaqueAndReused();
    void matchesLayeredSoftwareRendering();
};

void StaticBackgroundTest::cachedTilesAreOpaqueAndReused() {
        StaticBackgroundProvider provider(QStringLiteral(TATER_TUBE_TEST_APP_ROOT));
        for (int frame = 0; frame < 12; ++frame) {
            QSize size;
            const QString key = QString("off-air/%1").arg(frame);
            const QImage tile = provider.requestImage(key, &size, {});
            QCOMPARE(size, QSize(96, 72));
            QCOMPARE(tile.format(), QImage::Format_RGB32);
            QVERIFY(!tile.hasAlphaChannel());
            QCOMPARE(provider.requestImage(key, nullptr, {}).cacheKey(), tile.cacheKey());
            if (frame)
                QVERIFY(tile != provider.requestImage("off-air/0", nullptr, {}));
        }
        for (const QString &key : {"off-air/-1", "off-air/12", "off-air/bad", "other/0"})
            QVERIFY(provider.requestImage(key, nullptr, {}).isNull());
    }

void StaticBackgroundTest::matchesLayeredSoftwareRendering() {
        QQmlEngine engine;
        engine.addImageProvider("staticbackground",
            new StaticBackgroundProvider(QStringLiteral(TATER_TUBE_TEST_APP_ROOT)));
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors) warnings.append(error.toString());
        });
        const QString assets = QUrl::fromLocalFile(
            QStringLiteral(TATER_TUBE_TEST_APP_ROOT "/assets/images/")).toString();
        // Independent reference using the original image layers and opacities.
        const QString reference = QString(R"QML(
import QtQuick
Item {
 property int frameIndex: 0
 Rectangle { anchors.fill: parent; color: "#030303" }
 Item {
  anchors.fill: parent
  clip: true
  Image {
   anchors.fill: parent
   source: "%1static-noise-strip.png"
   sourceClipRect: Qt.rect(parent.parent.frameIndex * 96, 0, 96, 72)
   fillMode: Image.Tile; smooth: false; opacity: 0.82
  }
  Image {
   x: -48; y: -24; width: parent.width + 96; height: parent.height + 72
   source: "%1static-noise-strip.png"
   sourceClipRect: Qt.rect(((parent.parent.frameIndex + 5) % 12) * 96, 0, 96, 72)
   fillMode: Image.Tile; smooth: false; opacity: 0.20
  }
 }
 Image {
  anchors.fill: parent; source: "%1static-scanlines.png"
  fillMode: Image.Tile; smooth: false; opacity: 0.68
 }
 Rectangle { anchors.fill: parent; color: "#000000"; opacity: 0.16 }
})QML").arg(assets);
        QQmlComponent oldComponent(&engine);
        oldComponent.setData(reference.toUtf8(), QUrl());
        QVERIFY2(oldComponent.isReady(), qPrintable(oldComponent.errorString()));
        QScopedPointer<QObject> oldObject(oldComponent.create());
        auto *oldItem = qobject_cast<QQuickItem *>(oldObject.data());
        QVERIFY(oldItem);
        QQmlComponent newComponent(&engine, QUrl::fromLocalFile(QStringLiteral(
            TATER_TUBE_TEST_APP_ROOT "/views/Components/StaticBackground.qml")));
        QVERIFY2(newComponent.isReady(), qPrintable(newComponent.errorString()));
        QScopedPointer<QObject> newObject(newComponent.create());
        auto *newItem = qobject_cast<QQuickItem *>(newObject.data());
        QVERIFY(newItem);
        newItem->setProperty("running", false);
        QQuickWindow window;
        oldItem->setParentItem(window.contentItem());
        newItem->setParentItem(window.contentItem());
        for (const QSize size : {QSize(640, 480), QSize(1024, 768)}) {
            window.resize(size);
            oldItem->setSize(size);
            newItem->setSize(size);
            window.show();
            for (int frame : {0, 5, 11}) {
                oldItem->setProperty("frameIndex", frame);
                newItem->setProperty("frameIndex", frame);
                oldItem->setVisible(true);
                newItem->setVisible(false);
                QTest::qWait(30);
                const QImage expected = window.grabWindow().convertToFormat(QImage::Format_RGB32);
                oldItem->setVisible(false);
                newItem->setVisible(true);
                QTest::qWait(30);
                const QImage actual = window.grabWindow().convertToFormat(QImage::Format_RGB32);
                QVERIFY(!actual.isNull());
                QCOMPARE(actual.size(), expected.size());
                quint64 difference = 0;
                int maximum = 0;
                for (int y = 0; y < actual.height(); ++y) {
                    const auto *a = reinterpret_cast<const QRgb *>(actual.constScanLine(y));
                    const auto *e = reinterpret_cast<const QRgb *>(expected.constScanLine(y));
                    for (int x = 0; x < actual.width(); ++x) {
                        const int delta = qAbs(qRed(a[x]) - qRed(e[x]));
                        difference += delta;
                        maximum = qMax(maximum, delta);
                        QCOMPARE(qRed(a[x]), qGreen(a[x]));
                        QCOMPARE(qRed(a[x]), qBlue(a[x]));
                    }
                }
                if (!qEnvironmentVariableIsEmpty("TATER_BACKGROUND_TEST_PREVIEW")) {
                    const QString path = qEnvironmentVariable("TATER_BACKGROUND_TEST_PREVIEW");
                    expected.save(path + "/background-original.png");
                    actual.save(path + "/background-cached.png");
                    qInfo() << "frame" << frame << "size" << size
                            << "mean pixel error" << double(difference) / (actual.width() * actual.height())
                            << "maximum" << maximum;
                }
                QVERIFY2(double(difference) / (actual.width() * actual.height()) < 2.0,
                         qPrintable(QString("Mean pixel error %1").arg(
                             double(difference) / (actual.width() * actual.height()))));
                QVERIFY2(maximum <= 4, qPrintable(QString("Maximum pixel error %1").arg(maximum)));
            }
        }
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }
QTEST_MAIN(StaticBackgroundTest)
#include "StaticBackgroundTest.moc"
