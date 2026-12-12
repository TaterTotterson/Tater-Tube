#include "player/MpvIpc.h"
#include <QtTest>

class MpvIpcTest : public QObject {
    Q_OBJECT
private slots:
    void oldPlayerOptionsStayInFourthElement() {
        const QJsonObject options{{"start", "5.0"}};
        const auto command = MpvIpc::loadfile("second.mp4", options, false);
        QCOMPARE(command.size(), 4);
        QCOMPARE(command.at(3).toObject(), options);
    }
    void newPlayerGetsInsertionIndex() {
        const QJsonObject options{{"http-header-fields", "Test: value"}};
        const auto command = MpvIpc::loadfile("second.mp4", options, true);
        QCOMPARE(command.size(), 5);
        QCOMPARE(command.at(3).toInt(), -1);
        QCOMPARE(command.at(4).toObject(), options);
    }
    void detectsActualCommandSchema() {
        const QJsonArray oldArgs{QJsonObject{{"name", "url"}}, QJsonObject{{"name", "flags"}},
                                QJsonObject{{"name", "options"}}};
        QVERIFY(!MpvIpc::loadfileHasIndex({QJsonObject{{"name", "loadfile"}, {"args", oldArgs}}}));
        auto newArgs = oldArgs;
        newArgs.insert(2, QJsonObject{{"name", "index"}});
        QVERIFY(MpvIpc::loadfileHasIndex({QJsonObject{{"name", "loadfile"}, {"args", newArgs}}}));
    }
};
QTEST_GUILESS_MAIN(MpvIpcTest)
#include "MpvIpcTest.moc"
