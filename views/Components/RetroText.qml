import QtQuick

Text {
    color: root.primaryColor
    textFormat: Text.PlainText
    font.family: root.globalFont
    font.capitalization: Font.AllUppercase
    font.pixelSize: Math.round(root.sh * .041)
    elide: Text.ElideRight
    verticalAlignment: Text.AlignVCenter
}
