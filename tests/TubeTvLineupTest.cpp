#include "modules/usenet/TubeTvLineup.h"
#include <QtTest>

class TubeTvLineupTest : public QObject {
    Q_OBJECT
    QJsonObject channel(int count) {
        QJsonArray schedule;
        for (int i = 0; i < count; ++i)
            schedule.append(QJsonObject{{"start", i * 10}, {"end", (i + 1) * 10},
                                        {"duration", 10}, {"title", QString::number(i)}});
        return {{"number", "02"}, {"totalDuration", count * 10}, {"schedule", schedule}};
    }
private slots:
    void largeHistoryHasBoundedWindow() {
        const auto source = channel(23000);
        const auto result = TubeTvLineup::windowedChannel(source, 210005);
        const auto rows = result.value("schedule").toArray();
        QCOMPARE(rows.size(), 128);
        QCOMPARE(rows.first().toObject().value("start").toInt(), 209990);
        QCOMPARE(rows.at(1).toObject().value("title").toString(), "21000");
        QCOMPARE(rows.at(2).toObject().value("title").toString(), "21001");
        QCOMPARE(result.value("totalDuration"), source.value("totalDuration"));
    }
    void endOfGuideNeverWrapsIntoHistory() {
        const auto source = channel(1000);
        const auto rows = TubeTvLineup::windowedChannel(source, 9995).value("schedule").toArray();
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.first().toObject().value("start").toInt(), 9980);
        QCOMPARE(rows.last().toObject().value("title").toString(), "999");
        QCOMPARE(TubeTvLineup::windowedChannel(channel(4), 15), channel(4));
    }
    void parsesServerNanosecondsAndTimezone() {
        const auto parsed = TubeTvLineup::timestamp("2026-12-12T06:07:48.058126896-06:00");
        QVERIFY(parsed.isValid());
        QCOMPARE(parsed.toUTC().toString(Qt::ISODateWithMs), "2026-12-12T12:07:48.058Z");
    }
};
QTEST_GUILESS_MAIN(TubeTvLineupTest)
#include "TubeTvLineupTest.moc"
