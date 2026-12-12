import QtQuick

Row {
    id: appBar
    
    // Custom Properties 
    property url iconSource: "../../assets/images/logo.svg"
    property real iconHeight: root.uiFont(0.05)
    property string title: "TATER TUBE"
    property string subtitle: ""
    readonly property real availableWidth: Math.max(0, root.sw - x - root.contentLeft)

    spacing: root.sw * (root.handheldUi ? 0.01875 : 0.025)
    Item {
        id: iconContainer
        visible: appBar.iconSource !== ""
        width: iconImg.width
        anchors.verticalCenter: parent.verticalCenter
        height: appBar.iconHeight
        Image {
            visible: iconEffect.status !== Loader.Ready
            id: iconImg
            height: parent.height
            sourceSize.height: height
            source: appBar.iconSource
        }
        Loader {
            id: iconEffect
            anchors.fill: iconImg
            active: qtQuickEffectsAvailable && GraphicsInfo.api !== GraphicsInfo.Software
            source: "IconColorEffect.qml"
            onLoaded: {
                item.source = iconImg
                item.colorizationColor = Qt.binding(function() { return root.accentColor; })
            }
        }
    }

    Text {
        id: titleText
        text: appBar.title
        width: root.handheldUi
               ? Math.min(implicitWidth, Math.max(0, appBar.availableWidth
                          - (iconContainer.visible ? iconContainer.width + appBar.spacing : 0)
                          - (appBar.subtitle !== "" ? appBar.availableWidth * 0.25 : 0)))
               : implicitWidth
        elide: Text.ElideRight
        color: root.primaryColor
        font.family: root.globalFont
        font.capitalization: Font.AllUppercase
        anchors.verticalCenter: parent.verticalCenter
        font.pixelSize: root.uiFont(0.05) //24
    }

    Rectangle {
        id: divider
        visible: appBar.subtitle !== ""
        color: root.secondaryColor
        anchors.verticalCenter: parent.verticalCenter
        width: root.sw * 0.0015625 //1
        height: root.sh * 0.05 //24
    }

    Text {
        text: appBar.subtitle
        width: root.handheldUi
               ? Math.max(0, appBar.availableWidth - titleText.width
                          - (iconContainer.visible ? iconContainer.width : 0)
                          - divider.width - appBar.spacing * 3)
               : implicitWidth
        elide: Text.ElideRight
        color: root.secondaryColor
        font.family: root.globalFont
        font.capitalization: Font.AllUppercase
        anchors.verticalCenter: parent.verticalCenter
        font.pixelSize: root.uiFont(0.0333333) //16
    }
}
