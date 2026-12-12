#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace MpvIpc {
// Query command-list rather than guessing from the OS or an mpv version string.
// mpv 0.38 inserted an index before loadfile's per-file options.
inline bool loadfileHasIndex(const QJsonArray &commands) {
    for (const auto &value : commands) {
        const auto command = value.toObject();
        if (command.value("name").toString() != "loadfile") continue;
        for (const auto &arg : command.value("args").toArray())
            if (arg.toObject().value("name").toString() == "index") return true;
    }
    return false;
}

inline QJsonArray loadfile(const QString &url, const QJsonObject &options, bool hasIndex) {
    QJsonArray command{"loadfile", url, "replace"};
    if (hasIndex) command.append(-1);
    command.append(options);
    return command;
}
}
