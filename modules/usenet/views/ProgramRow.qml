import QtQuick
import Components

RetroRow {
    required property var modelData
    required property int index
    readonly property bool folder: modelData.type === "localFolder"
    readonly property real seconds: (modelData.viewOffset || 0)/1000 || modelData.viewOffsetSeconds || 0
    readonly property real lengthSeconds: modelData.durationSeconds || modelData.duration || 0
    band: index%2 === 0
    symbol: folder ? "tube" : ""
    detail: folder ? "Open" : seconds > 0 ? "Resume" : modelData.durationDisplay || modelData.sizeText || ""
    progress: seconds > 0 && lengthSeconds > 0 ? seconds/lengthSeconds : -1
}
