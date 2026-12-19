#pragma once

#include <QString>

class QTextStream;

namespace RetroControls {
inline const QString deviceConfig = QStringLiteral("/opt/muos/device/control/retroarch.device.cfg");

void write(QTextStream &out, const QString &dataRoot, const QString &system,
           const QString &game, const QString &core, const QString &devicePath);
}
