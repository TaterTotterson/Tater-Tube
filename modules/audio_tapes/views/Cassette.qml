pragma ComponentBehavior: Bound
import QtQuick
import Components

// A fixed label and case with two small, independently rotated reel hubs.
Item {
    id: shell
    required property string album
    required property real progress
    required property real angle
    required property string side
    readonly property real sx: width / 370
    readonly property real sy: height / 151
    readonly property real u: Math.min(sx,sy)
    readonly property color paper: "#fff0d0"
    readonly property color ink: "#16141b"

    Rectangle {
        anchors.fill: parent; radius: 9*shell.u
        border.width: Math.max(1,shell.u); border.color: "#65636a"
        gradient: Gradient {
            GradientStop { position: 0; color: "#403f47" }
            GradientStop { position: .6; color: "#201f24" }
            GradientStop { position: 1; color: "#37353d" }
        }
    }
    Repeater {
        model: 87
        Rectangle {
            required property int index
            x: (13 + index*4)*shell.sx; y: 5*shell.sy; height: 137*shell.sy
            width: Math.max(1,shell.u); color: "#25242a"
        }
    }
    Rectangle {
        x: 16*shell.sx; y: 9*shell.sy; width: 338*shell.sx; height: 107*shell.sy
        radius: 5*shell.u; border.width: 2*shell.u; border.color: shell.ink
        gradient: Gradient {
            GradientStop { position: 0; color: "#fff6dc" }
            GradientStop { position: .7; color: "#f8ebce" }
            GradientStop { position: 1; color: "#e5d6bb" }
        }
    }
    Rectangle {
        x: 24*shell.sx; y: 15*shell.sy; width: 25*shell.sx; height: 24*shell.sy
        radius: 2*shell.u; color: shell.ink
        RetroText { anchors.centerIn: parent; text: shell.side; color: shell.paper; font.pixelSize: 20*shell.u }
    }
    RetroText {
        x: 55*shell.sx; width: 238*shell.sx; y: 11*shell.sy; height: 28*shell.sy
        horizontalAlignment: Text.AlignHCenter
        text: shell.album; color: "#30293a"; font.italic: true; font.bold: true
        font.pixelSize: 21*shell.u; minimumPixelSize: Math.round(14*shell.u); fontSizeMode: Text.HorizontalFit
    }
    Rectangle { x: 55*shell.sx; width: 238*shell.sx; y: 38*shell.sy; height: shell.sy; color: "#b6997f" }
    RetroText {
        x: 302*shell.sx; width: 44*shell.sx; y: 11*shell.sy; height: 28*shell.sy
        text: "C60"; font.pixelSize: 18*shell.u; color: shell.ink; horizontalAlignment: Text.AlignHCenter
    }
    Repeater {
        model: ["#ffb735","#ff7900","#f04223","#bc2934"]
        Rectangle {
            required property int index
            required property string modelData
            x: 18*shell.sx; y: (45+index*11)*shell.sy; width: 334*shell.sx; height: 11*shell.sy+.5
            color: modelData
        }
    }
    Rectangle {
        x: 68*shell.sx; y: 41*shell.sy; width: 234*shell.sx; height: 52*shell.sy
        color: shell.ink; radius: height/2; border.width: 1.5*shell.u; border.color: "#5b4f46"
    }
    Rectangle {
        x: 126*shell.sx; y: 49*shell.sy; width: 118*shell.sx; height: 36*shell.sy
        radius: 2*shell.u; clip: true
        gradient: Gradient {
            GradientStop { position: 0; color: "#544a4d" }
            GradientStop { position: .5; color: "#b2a38d" }
            GradientStop { position: 1; color: "#7b6e63" }
        }
        Repeater {
            model: 2
            Rectangle {
                required property int index
                width: height; height: (84+58*Math.sqrt(index ? shell.progress : 1-shell.progress))*shell.sx
                radius: width/2; color: "#2b2024"
                anchors.verticalCenter: parent.verticalCenter
                x: (index ? 149 : -31)*shell.sx - width/2
            }
        }
        Repeater {
            model: 13
            Rectangle {
                required property int index
                width: 1.4*shell.sx; height: (index%3 ? 4 : 8)*shell.sy
                x: (10+index*8)*shell.sx; y: 2*shell.sy; color: shell.paper
            }
        }
    }
    Repeater {
        model: 2
        Rectangle {
            id: spindle
            required property int index
            x: (index ? 275 : 95)*shell.sx - width/2
            y: 67*shell.sy - height/2
            width: 44*shell.u; height: width; radius: width/2
            color: "#09090e"; border.width: 1.5*shell.u; border.color: "#57565a"
            Rectangle {
                anchors.centerIn: parent; width: 34*shell.u; height: width; radius: width/2
                color: "#211f25"; border.color: shell.paper; border.width: 4.6*shell.u
                rotation: shell.angle + spindle.index*25
                Repeater {
                    model: 6
                    Item {
                        required property int index
                        anchors.fill: parent; rotation: index*60
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 3*shell.u; width: 5*shell.u; height: 6*shell.u; color: shell.paper
                        }
                    }
                }
            }
        }
    }
    RetroText { x: 30*shell.sx; y: 94*shell.sy; height: 17*shell.sy; text: "TYPE I"; font.pixelSize: 12*shell.u; color: shell.ink }
    RetroText {
        x: 223*shell.sx; y: 94*shell.sy; height: 17*shell.sy; width: 116*shell.sx
        horizontalAlignment: Text.AlignRight; text: "Normal bias"; font.pixelSize: 12*shell.u; color: shell.ink
    }
    Row {
        anchors.horizontalCenter: parent.horizontalCenter; y: 99*shell.sy; spacing: 2*shell.sx
        Repeater {
            model: ["#292326","#484039","#7c7062","#a89680","#ffb631","#ff7900","#ee4724","#c72b32"]
            Rectangle { required property string modelData; width: 8*shell.sx; height: 7*shell.sy; color: modelData }
        }
    }
    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter; y: 121*shell.sy
        width: 216*shell.sx; height: 29*shell.sy; radius: 5*shell.u; color: "#28272e"
        Repeater {
            model: 7
            Rectangle { required property int index; width: parent.width; height: shell.sy; y: (3+index*3)*shell.sy; color: "#48474f" }
        }
    }
    Repeater {
        model: [111,141,229,259]
        Rectangle {
            required property int modelData
            width: 13*shell.u; height: width; radius: width/2
            x: modelData*shell.sx-width/2; y: 136*shell.sy-height/2
            color: "#110f16"; border.color: "#666269"; border.width: shell.u
        }
    }
    Repeater {
        model: [[9,9],[361,9],[9,140],[361,140],[185,133]]
        Rectangle {
            required property var modelData
            width: 10*shell.u; height: width; radius: width/2
            x: modelData[0]*shell.sx-width/2; y: modelData[1]*shell.sy-height/2
            color: "#918d86"; border.color: "#111016"; border.width: 1.5*shell.u
            Rectangle { anchors.centerIn: parent; width: 5.6*shell.u; height: 1.5*shell.u; color: shell.ink }
            Rectangle { anchors.centerIn: parent; height: 5.6*shell.u; width: 1.5*shell.u; color: shell.ink }
        }
    }
}
