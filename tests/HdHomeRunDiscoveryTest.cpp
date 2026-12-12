#include "network/HdHomeRunDiscovery.h"
#include <QtTest>

class HdHomeRunDiscoveryTest : public QObject {
    Q_OBJECT
    QByteArray packet(QByteArray payload) {
        QByteArray result;
        result.append(char(0)); result.append(char(3));
        result.append(char(payload.size() >> 8)); result.append(char(payload.size()));
        result += payload;
        const auto checksum = qToLittleEndian(HdHomeRunDiscovery::crc(result));
        result.append(reinterpret_cast<const char *>(&checksum), 4);
        return result;
    }
private slots:
    void recognizesTunerAndUsesReplyAddress() {
        const auto data = packet(QByteArray::fromHex("0104000000010204101234562a0869676e6f72656400"));
        const auto device = HdHomeRunDiscovery::parseReply(data, QHostAddress("10.0.0.2"));
        QCOMPARE(device.value("baseUrl").toString(), "http://10.0.0.2");
        QCOMPARE(device.value("deviceId").toString(), "10123456");
    }
    void rejectsMalformedOrNonTunerReplies() {
        const QHostAddress peer("10.0.0.2");
        auto data = packet(QByteArray::fromHex("010400000001"));
        data[5] = char(99);
        QVERIFY(HdHomeRunDiscovery::parseReply(data, peer).isEmpty());
        QVERIFY(HdHomeRunDiscovery::parseReply(packet(QByteArray::fromHex("010400000005")), peer).isEmpty());
        QVERIFY(HdHomeRunDiscovery::parseReply(packet(QByteArray::fromHex("01080000")), peer).isEmpty());
    }
};
QTEST_GUILESS_MAIN(HdHomeRunDiscoveryTest)
#include "HdHomeRunDiscoveryTest.moc"
