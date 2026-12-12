#pragma once
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace TubeTvLineup {
inline QDateTime timestamp(QString text) {
    // Some servers emit nanoseconds; Qt's ISO parser needs milliseconds.
    static const QRegularExpression fraction(QStringLiteral("(\\.\\d{3})\\d+"));
    text.replace(fraction, QStringLiteral("\\1"));
    return QDateTime::fromString(text, Qt::ISODateWithMs);
}

inline QJsonObject windowedChannel(QJsonObject channel, double elapsedSeconds,
                                  int maximum = 128) {
    const auto schedule = channel.value("schedule").toArray();
    if (schedule.size() <= maximum || maximum < 3) return channel;
    const double duration = channel.value("totalDuration").toDouble();
    const double position = duration > 0 ? std::fmod(std::max(0.0, elapsedSeconds), duration) : 0;
    // Server schedules are sorted by their original timeline offsets.
    int low = 0, high = schedule.size();
    while (low < high) {
        const int middle = low + (high - low) / 2;
        if (schedule.at(middle).toObject().value("end").toDouble() <= position)
            low = middle + 1;
        else high = middle;
    }
    const int current = std::min(low, int(schedule.size()) - 1);
    QList<int> indices;
    for (int offset = -1; offset < maximum - 1; ++offset)
        indices.append((current + offset + schedule.size()) % schedule.size());
    std::sort(indices.begin(), indices.end());
    QJsonArray window;
    for (const int index : indices) window.append(schedule.at(index));
    // Keep absolute start/end offsets and the full cycle duration. Both
    // playback seeking and the guide must stay aligned with the server.
    channel.insert("schedule", window);
    channel.insert("scheduleWindowed", true);
    return channel;
}
}
