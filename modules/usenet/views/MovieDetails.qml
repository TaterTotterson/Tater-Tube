import QtQuick
import Components

Item {
    id: movie
    required property var frame
    required property var entry
    required property string metadata
    required property real progress
    readonly property real u: frame.unit
    x: frame.inset; y: frame.bodyTop
    width: frame.span; height: frame.space

    SectionArt {
        id: art
        anchors.right: parent.right
        width: movie.width*.46; height: movie.height
        picture: movie.entry.pixelPoster || movie.entry.poster || movie.entry.backdrop || ""
        fit: !!(movie.entry.pixelPoster || movie.entry.poster)
    }
    Column {
        anchors.verticalCenter: parent.verticalCenter
        width: movie.width - (art.ready ? art.width + movie.frame.gap : 0)
        spacing: movie.u*2
        RetroText {
            width: parent.width
            text: movie.progress > 0 ? "Continue watching" : "Movie"
            color: root.accentColor; font.pixelSize: Math.round(movie.u*3.68)
        }
        RetroText {
            width: parent.width; text: movie.entry.title || ""
            wrapMode: Text.Wrap; maximumLineCount: 3
            font.pixelSize: Math.round(movie.u*5.55)
        }
        RetroText {
            width: parent.width; text: movie.metadata; visible: !!text
            color: root.secondaryColor; font.pixelSize: Math.round(movie.u*3.65)
            wrapMode: Text.Wrap; maximumLineCount: 2
        }
        Rectangle {
            visible: movie.progress>0
            width: parent.width; height: movie.u
            color: root.tertiaryColor
            Rectangle { width: parent.width*Math.min(1,movie.progress); height: parent.height; color: root.accentColor }
        }
        RetroText {
            width: parent.width; text: movie.entry.description || movie.entry.tagline || ""
            visible: !!text; font.capitalization: Font.MixedCase
            wrapMode: Text.Wrap; maximumLineCount: 6
            font.pixelSize: Math.round(movie.u*3.62)
        }
        Rectangle {
            height: movie.u*7
            width: actionName.implicitWidth+movie.u*10
            color: root.accentColor
            PixelIcon {
                symbol: "play"; ink: root.surfaceColor
                anchors.verticalCenter: parent.verticalCenter
                x: movie.u*2; width: movie.u*4
            }
            RetroText {
                id: actionName
                anchors.verticalCenter: parent.verticalCenter
                x: movie.u*7; text: movie.frame.action; color: root.surfaceColor
                font.pixelSize: Math.round(movie.u*4.1)
            }
        }
    }
}
