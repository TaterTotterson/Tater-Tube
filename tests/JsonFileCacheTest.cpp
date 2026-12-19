#include "JsonFileCache.h"
#include <QDateTime>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTest>

class JsonFileCacheTest : public QObject {
    Q_OBJECT
private slots:
    void reusesTheParsedObjectAndDetectsChanges() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString path = temp.filePath("catalog.json");
        int revision = 0;
        const auto write = [&](const QByteArray &contents) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            QCOMPARE(file.write(contents), contents.size());
            QVERIFY(file.flush());
            // Give each in-place edit a distinct timestamp even on filesystems
            // whose write timestamps use the same kernel clock tick.
            QVERIFY(file.setFileTime(QDateTime::fromMSecsSinceEpoch(1800000000000LL + ++revision * 1000),
                                     QFileDevice::FileModificationTime));
        };
        JsonFileCache cache;
        QVERIFY(cache.read(path).isEmpty());
        write("{\"version\":1}");
        const auto first = cache.read(path);
        const auto reused = cache.read(path);
        QCOMPARE(first.value("version").toInt(), 1);
        QCOMPARE(&*first.constBegin(), &*reused.constBegin());
        write("{\"version\":2}");
        QCOMPARE(cache.read(path).value("version").toInt(), 2);
        write("broken json");
        QVERIFY(cache.read(path).isEmpty());
        write("{\"version\":3}");
        QCOMPARE(cache.read(path).value("version").toInt(), 3);
        QVERIFY(QFile::remove(path));
        QVERIFY(cache.read(path).isEmpty());
    }

    void detectsAtomicReplacementWithTheSameSizeAndTimestamp() {
#ifdef Q_OS_UNIX
        QTemporaryDir temp;
        const QString path = temp.filePath("catalog.json");
        const auto timestamp = QDateTime::fromMSecsSinceEpoch(1800000000000LL);
        const auto replace = [&](int value) {
            QSaveFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(QString("{\"version\":%1}").arg(value).toUtf8());
            QVERIFY(file.commit());
            QFile stamp(path);
            QVERIFY(stamp.open(QIODevice::ReadWrite));
            QVERIFY(stamp.setFileTime(timestamp, QFileDevice::FileModificationTime));
        };
        JsonFileCache cache;
        replace(1);
        QCOMPARE(cache.read(path).value("version").toInt(), 1);
        replace(2);
        QCOMPARE(cache.read(path).value("version").toInt(), 2);
        const auto parsed = cache.read(path);
        cache.clear();
        const auto reloaded = cache.read(path);
        QCOMPARE(reloaded.value("version").toInt(), 2);
        QVERIFY(&*parsed.constBegin() != &*reloaded.constBegin());
#endif
    }
};
QTEST_MAIN(JsonFileCacheTest)
#include "JsonFileCacheTest.moc"
