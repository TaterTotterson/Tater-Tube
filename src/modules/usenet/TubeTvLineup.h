#pragma once
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>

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
    const double position = std::max(0.0, elapsedSeconds);
    // Server schedules are sorted by their original timeline offsets.
    int low = 0, high = schedule.size();
    while (low < high) {
        const int middle = low + (high - low) / 2;
        if (schedule.at(middle).toObject().value("end").toDouble() <= position)
            low = middle + 1;
        else high = middle;
    }
    // A legacy server may send its entire guide. Keep the preceding row
    // for clock skew and only the actual upcoming rows, never old history.
    const int first = std::max(0, low - 1);
    const int last = std::min(int(schedule.size()), first + maximum);
    QJsonArray window;
    for (int index = first; index < last; ++index) window.append(schedule.at(index));
    channel.insert("schedule", window);
    channel.insert("scheduleWindowed", true);
    return channel;
}
}
