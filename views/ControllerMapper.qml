import QtQuick
import Components

FocusScope {
    id: page
    objectName: "controllerSetupPage"
    signal goBack()
    property var navParams: ({})
    property var navListState: ({})
    property string selectedController: ""
    property string selectedName: "No controller"
    property string mode: "home"
    property var draft: ({})
    property var rows: []
    property string message: ""
    property string captureKey: ""
    property bool closing: false
    property int secondsLeft: 0
    property var steps: [
        { id: "up", title: "D-pad Up" }, { id: "down", title: "D-pad Down" },
        { id: "left", title: "D-pad Left" }, { id: "right", title: "D-pad Right" },
        { id: "b", title: "Confirm / Bottom Face" }, { id: "a", title: "Back / Right Face" },
        { id: "y", title: "Left Face" }, { id: "x", title: "Top Face" },
        { id: "select", title: "Select" }, { id: "start", title: "Start / Pause" },
        { id: "l", title: "Left Bumper" }, { id: "r", title: "Right Bumper" },
        { id: "l2", title: "Left Trigger / Page Up" }, { id: "r2", title: "Right Trigger / Page Down" },
        { id: "l3", title: "Left Stick Click" }, { id: "r3", title: "Right Stick Click" },
        { id: "l_x_minus", title: "Left Stick Left" }, { id: "l_x_plus", title: "Left Stick Right" },
        { id: "l_y_minus", title: "Left Stick Up" }, { id: "l_y_plus", title: "Left Stick Down" },
        { id: "r_x_minus", title: "Right Stick Left" }, { id: "r_x_plus", title: "Right Stick Right" },
        { id: "r_y_minus", title: "Right Stick Up" }, { id: "r_y_plus", title: "Right Stick Down" },
        { id: "menu", title: "Playback Menu" }, { id: "home", title: "Home / Exit Game" }
    ]
    focus: true
    function clone(value) { return JSON.parse(JSON.stringify(value || {})) }
    function loadSelected() {
        if (!inputManager.selectController(selectedController)) {
            var pads = inputManager.controllers
            if (!pads.length) { selectedName = "No controller"; draft = ({}); rebuild(); return }
            selectedController = pads[0].id
            inputManager.selectController(selectedController)
        }
        var all = inputManager.controllers
        for (var i = 0; i < all.length; i++) if (all[i].id === selectedController) selectedName = all[i].name
        draft = clone(inputManager.getControllerMapping())
        rebuild()
    }
    function rebuild() {
        var keep = list.currentIndex
        var items = []
        if (mode === "edit") {
            items.push({ title: "Test and Save Changes", action: "preview" })
            var bindings = draft.bindings || {}
            for (var i = 0; i < steps.length; i++) {
                var binding = bindings[steps[i].id] || {}
                items.push({ title: steps[i].title, value: binding.label || "UNASSIGNED", key: steps[i].id, action: "record" })
            }
            items.push({ title: "Discard Changes", action: "discard" })
        } else if (mode === "preview") {
            items = [{ title: "Keep This Mapping", action: "keep" }, { title: "Revert to Saved Mapping", action: "revert" }]
        } else if (mode === "test") {
            var snapshot = inputManager.controllerState
            var buttons = snapshot.buttons || {}
            var pressed = []
            for (var b in buttons) if (buttons[b]) pressed.push(b.replace(/_/g, " "))
            items.push({ title: "Buttons / D-pad", value: pressed.join(" + ") || "RELEASED" })
            var axes = snapshot.axes || {}
            for (var a in axes) items.push({ title: a.replace(/_/g, " "), value: (axes[a] * 100).toFixed(0) + "%", axis: axes[a] })
            items.push({ title: "Finish Test", action: "end_test" })
        } else {
            items = [
                { title: "Controller", value: selectedName, action: "controller" },
                { title: "Test Buttons and Sticks", action: "test" },
                { title: "Remap Buttons", action: "edit" },
                { title: "Menu Stick Threshold", value: (draft.menu_deadzone || 50) + "%", action: "deadzone" },
                { title: "Test and Save Changes", action: "preview" },
                { title: "Restore Defaults", action: "defaults" }
            ]
        }
        rows = items
        list.currentIndex = Math.max(0, Math.min(keep, rows.length - 1))
    }
    function setMode(next) {
        mode = next
        rebuild()
        // Open Remap on the first binding. Test and Save stays one row above.
        list.currentIndex = next === "edit" ? 1 : 0
    }
    function adjust(delta) {
        var row = rows[list.currentIndex]
        if (!row) return
        if (row.action === "controller") {
            var pads = inputManager.controllers
            if (!pads.length) return
            var index = 0
            for (var i = 0; i < pads.length; i++) if (pads[i].id === selectedController) index = i
            selectedController = pads[(index + delta + pads.length) % pads.length].id
            loadSelected()
            message = "Selected controller. Unsaved changes were discarded."
        } else if (row.action === "deadzone") {
            var updated = clone(draft)
            updated.menu_deadzone = Math.max(10, Math.min(80, (draft.menu_deadzone || 50) + delta * 5))
            draft = updated
            message = "Menu activation threshold only. Test and save to keep it. Game stick settings are separate."
            rebuild()
        } else if (row.action === "record" && delta < 0) {
            var next = clone(draft)
            if (!next.bindings) next.bindings = {}
            delete next.bindings[row.key]
            draft = next
            message = "Binding cleared in draft. D-pad, Confirm and Back are required to save."
            rebuild()
        }
    }
    function activate() {
        var row = rows[list.currentIndex]
        if (!row) return
        message = ""
        if (row.action === "controller") adjust(1)
        else if (row.action === "edit") setMode("edit")
        else if (row.action === "deadzone") adjust(1)
        else if (row.action === "discard") { loadSelected(); setMode("home"); message = "Changes discarded." }
        else if (row.action === "test") {
            if (!inputManager.selectController(selectedController)) { message = "Connect the selected controller first."; return }
            inputManager.beginControllerTest(); setMode("test"); testTimer.restart()
        } else if (row.action === "end_test") endTest()
        else if (row.action === "record") {
            if (!inputManager.selectController(selectedController)) { message = "Connect the selected controller first."; return }
            captureKey = row.key
            inputManager.beginControllerMapping()
            captureTimer.restart()
        } else if (row.action === "defaults") {
            if (!inputManager.selectController(selectedController)) { message = "Connect the selected controller first."; return }
            draft = clone(inputManager.defaultControllerMapping())
            message = "Defaults loaded in draft. Test and save to keep them."
            rebuild()
        } else if (row.action === "preview") {
            var error = inputManager.validateControllerMapping(draft)
            if (error) { message = error; return }
            if (!inputManager.selectController(selectedController) || !inputManager.previewControllerMapping(draft)) {
                message = "Could not test this controller. Reconnect it and try again."; return
            }
            secondsLeft = 15; setMode("preview"); countdown.restart()
        } else if (row.action === "revert") inputManager.cancelControllerPreview()
        else if (row.action === "keep") {
            if (!inputManager.keepControllerPreview()) message = "Could not save. The saved controls were restored."
        }
    }
    function endTest() { testTimer.stop(); inputManager.endControllerTest(); setMode("home") }
    function back() {
        if (captureKey) { captureTimer.stop(); captureKey = ""; inputManager.endControllerMapping() }
        else if (mode === "preview") inputManager.cancelControllerPreview()
        else if (mode === "test") endTest()
        else if (mode === "edit") setMode("home")
        else goBack()
    }
    Component.onCompleted: { selectedController = inputManager.activeController; loadSelected() }
    Component.onDestruction: {
        closing = true
        if (inputManager) {
            inputManager.cancelControllerPreview()
            inputManager.endControllerMapping()
            inputManager.endControllerTest()
        }
    }
    Connections {
        target: inputManager
        function onControllerMappingInput(input) {
            if (!page.captureKey) return
            var next = page.clone(page.draft)
            if (!next.bindings) next.bindings = {}
            next.bindings[page.captureKey] = input
            page.draft = next
            page.captureKey = ""; captureTimer.stop(); inputManager.endControllerMapping()
            page.message = "Input recorded in draft. Test and save when ready."
            page.rebuild()
        }
        function onControllerStateChanged() { if (page.mode === "test") page.rebuild() }
        function onControllerPreviewEnded(kept) {
            if (page.closing) return
            countdown.stop()
            page.loadSelected(); page.setMode("home")
            page.message = kept ? "Profile saved for this controller." : "Saved controls restored."
        }
        function onControllersChanged() {
            var found = false, pads = inputManager.controllers
            for (var i = 0; i < pads.length; i++) if (pads[i].id === page.selectedController) found = true
            if (!found) {
                captureTimer.stop(); page.captureKey = ""
                if (page.mode === "test") page.endTest()
                page.message = "Selected controller disconnected. Reconnect it or choose another controller."
            }
        }
    }
    Timer { id: captureTimer; interval: 8000; onTriggered: { page.captureKey = ""; inputManager.endControllerMapping(); page.message = "Recording cancelled. No binding changed." } }
    Timer { id: testTimer; interval: 60000; onTriggered: page.endTest() }
    Timer { id: countdown; interval: 1000; repeat: true; onTriggered: page.secondsLeft = Math.max(0, page.secondsLeft - 1) }
    AppBar {
        title: "Controller Setup"; subtitle: page.mode === "preview" ? page.secondsLeft + " SEC" : ""
        anchors.top: parent.top; anchors.topMargin: root.headerTop
        anchors.left: parent.left; anchors.leftMargin: root.headerLeft
    }
    ListView {
        id: list
        x: root.contentLeft; y: root.contentTop
        width: root.contentWidth; height: root.sh * 0.81 - y
        model: page.rows; clip: true; focus: true; spacing: root.sh * 0.008
        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
        delegate: Rectangle {
            required property var modelData
            required property int index
            width: list.width; height: Math.max(root.menuRowHeight, label.implicitHeight + root.sh * 0.018)
            color: list.currentIndex === index ? root.accentColor : "transparent"
            Text {
                id: label
                x: root.sw * 0.012; width: parent.width - x * 2; anchors.verticalCenter: parent.verticalCenter
                text: modelData.title + (modelData.value ? "  ·  " + modelData.value : "")
                font.family: root.globalFont; font.pixelSize: root.uiFont(0.034)
                color: list.currentIndex === index ? root.surfaceColor : root.primaryColor
                wrapMode: Text.WordWrap
            }
            Rectangle {
                visible: modelData.axis !== undefined
                anchors.bottom: parent.bottom; height: 3
                x: parent.width / 2 + Math.min(0, modelData.axis || 0) * parent.width / 2
                width: Math.abs(modelData.axis || 0) * parent.width / 2; color: root.secondaryColor
            }
        }
        Keys.onPressed: function(event) {
            if (event.key === Qt.Key_Escape || event.key === Qt.Key_Back || event.key === Qt.Key_Backspace) page.back()
            else if (page.captureKey) return
            else if (event.key === Qt.Key_Up) currentIndex = Math.max(0, currentIndex - 1)
            else if (event.key === Qt.Key_Down) currentIndex = Math.min(count - 1, currentIndex + 1)
            else if (event.key === Qt.Key_Left) page.adjust(-1)
            else if (event.key === Qt.Key_Right) page.adjust(1)
            else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if (!event.isAutoRepeat) page.activate()
            }
            else return
            event.accepted = true
        }
    }
    Text {
        x: root.contentLeft; y: root.sh * 0.84; width: root.contentWidth
        text: page.message || (page.mode === "preview" ? "Try navigation, then confirm Keep. Automatically reverts in " + page.secondsLeft + " seconds."
            : page.mode === "test" ? "Move sticks and press buttons. Back ends the test. Automatically ends after one minute."
            : page.mode === "edit" ? "CONFIRM: RECORD ONE INPUT    LEFT: CLEAR    BACK: RETURN\nOnly map controls you need. Changes remain a draft until tested and saved."
            : "LEFT / RIGHT: CHANGE    CONFIRM: SELECT    BACK: RETURN\nEach controller keeps its own profile. Saves affect Tater and RetroArch.")
        color: root.secondaryColor; font.family: root.globalFont; font.pixelSize: root.uiFont(0.025); wrapMode: Text.WordWrap
    }
    Rectangle {
        anchors.fill: parent; visible: page.captureKey !== ""; color: "#f0101010"
        Text {
            anchors.centerIn: parent; width: parent.width * 0.85; horizontalAlignment: Text.AlignHCenter
            text: "PRESS THE DESIRED INPUT\n\n" + page.captureKey.replace(/_/g, " ").toUpperCase() + "\n\nOnly the selected controller is recorded.\nWait eight seconds to cancel."
            font.family: root.globalFont; font.pixelSize: root.uiFont(0.04); color: "white"; wrapMode: Text.WordWrap
        }
    }
}
