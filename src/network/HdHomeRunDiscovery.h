#pragma once
#include <QObject>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QTimer>
#include <QUdpSocket>
#include <QVariantList>
#include <QtEndian>

// SiliconDust's local discovery protocol; no account or external service.
// https://github.com/Silicondust/libhdhomerun/blob/master/hdhomerun_pkt.h
class HdHomeRunDiscovery : public QObject {
    Q_OBJECT
public:
    explicit HdHomeRunDiscovery(QObject *parent = nullptr) : QObject(parent) {
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, [this]() {
            m_socket.close();
            emit devicesFound(m_devices);
        });
        connect(&m_socket, &QUdpSocket::readyRead, this, [this]() {
            while (m_socket.hasPendingDatagrams()) {
                QByteArray data(qMin<qint64>(m_socket.pendingDatagramSize(), 65536), '\0');
                QHostAddress peer;
                m_socket.readDatagram(data.data(), data.size(), &peer);
                const auto device = parseReply(data, peer);
                if (device.isEmpty()) continue;
                bool duplicate = false;
                for (const auto &known : m_devices)
                    if (known.toMap().value("baseUrl") == device.value("baseUrl")) duplicate = true;
                if (!duplicate) m_devices.append(device);
            }
        });
    }

    static quint32 crc(const QByteArray &data) {
        quint32 value = 0xffffffff;
        for (unsigned char byte : data) {
            value ^= byte;
            for (int bit = 0; bit < 8; ++bit)
                value = (value >> 1) ^ ((value & 1) ? 0xedb88320u : 0u);
        }
        return value ^ 0xffffffff;
    }

    static QByteArray requestPacket() {
        auto packet = QByteArray::fromHex("0002000c0104000000010204ffffffff");
        const quint32 checksum = qToLittleEndian(crc(packet));
        packet.append(reinterpret_cast<const char *>(&checksum), sizeof(checksum));
        return packet;
    }

    static QVariantMap parseReply(const QByteArray &packet, const QHostAddress &peer) {
        if (packet.size() < 8 || peer.protocol() != QAbstractSocket::IPv4Protocol) return {};
        const auto *data = reinterpret_cast<const uchar *>(packet.constData());
        if (qFromBigEndian<quint16>(data) != 3
            || packet.size() != qFromBigEndian<quint16>(data + 2) + 8
            || crc(packet.first(packet.size() - 4)) != qFromLittleEndian<quint32>(data + packet.size() - 4)) return {};
        quint32 type = 0, id = 0;
        const int end = packet.size() - 4;
        for (int pos = 4; pos < end;) {
            if (pos + 2 > end) return {};
            const auto tag = data[pos++];
            int size = data[pos++];
            if (size & 128) {
                if (pos >= end) return {};
                size = (size & 127) | (int(data[pos++]) << 7);
            }
            if (pos + size > end) return {};
            if (size == 4 && tag == 1) type = qFromBigEndian<quint32>(data + pos);
            if (size == 4 && tag == 2) id = qFromBigEndian<quint32>(data + pos);
            pos += size;
        }
        if (type != 1) return {};
        // Use the replying address so .local resolution is not required.
        return {{"baseUrl", "http://" + peer.toString()},
                {"deviceId", QString::number(id, 16).rightJustified(8, '0').toUpper()}};
    }

    Q_INVOKABLE void discover() {
        m_timer.stop();
        m_socket.close();
        m_devices.clear();
        const int generation = ++m_generation;
        if (!m_socket.bind(QHostAddress(QHostAddress::AnyIPv4), 0)) {
            QTimer::singleShot(0, this, [this]() { emit devicesFound({}); });
            return;
        }
        auto send = [this, generation]() {
            if (generation != m_generation || !m_timer.isActive()) return;
            const auto packet = requestPacket();
            m_socket.writeDatagram(packet, QHostAddress(QHostAddress::Broadcast), 65001);
            for (const auto &iface : QNetworkInterface::allInterfaces()) {
                if (!(iface.flags() & QNetworkInterface::IsUp) || (iface.flags() & QNetworkInterface::IsLoopBack)) continue;
                for (const auto &entry : iface.addressEntries())
                    if (!entry.broadcast().isNull()) m_socket.writeDatagram(packet, entry.broadcast(), 65001);
            }
        };
        m_timer.start(1400);
        send();
        QTimer::singleShot(400, this, send);
        QTimer::singleShot(800, this, send);
    }
signals:
    void devicesFound(const QVariantList &devices);
private:
    QUdpSocket m_socket;
    QTimer m_timer;
    QVariantList m_devices;
    int m_generation = 0;
};
