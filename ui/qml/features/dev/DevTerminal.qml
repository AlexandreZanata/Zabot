import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// A terminal inside Zabot. `key` separates the terminals: each session has its own, and it stays open
// when the screen changes. `command` is typed as soon as the terminal opens.
Rectangle {
    id: root
    property string key
    property string folder
    property string command: ""
    property string current: ""
    property bool opening: false
    readonly property bool exited: {
        const c = consoles.find(x => x.id === current)
        return c ? c.exited === true : false
    }
    property var consoles: []
    color: Theme.terminalBg
    clip: true

    function refresh() {
        consoles = Consoles.list(key)
        if (!consoles.some(c => c.id === current))
            current = consoles.length > 0 ? consoles[consoles.length - 1].id : ""
    }
    function ensure() {
        refresh()
        if (!visible || key === "" || folder === "" || current !== "" || opening)
            return
        opening = true
        Consoles.open(key, folder, view.columns, view.lines)
    }
    function closeAll() {
        for (const c of Consoles.list(key))
            Consoles.close(c.id)
    }
    onKeyChanged: {
        current = ""
        opening = false
        Qt.callLater(ensure)
    }
    onFolderChanged: Qt.callLater(ensure)
    onVisibleChanged: {
        if (visible) {
            Qt.callLater(ensure)
            view.forceActiveFocus()
        }
    }
    Component.onCompleted: Qt.callLater(ensure)

    Connections {
        target: Consoles
        function onListChanged() {
            root.refresh()
        }
        function onOpened(owner, id) {
            if (owner !== root.key)
                return
            root.opening = false
            root.refresh()
            root.current = id
            view.forceActiveFocus()
            if (root.command !== "")
                Consoles.sendText(id, root.command + "\n")
        }
        function onFailed(owner, message) {
            if (owner === root.key) {
                root.opening = false
                Dev.failed(message)
            }
        }
    }

    TerminalView {
        id: view
        anchors.fill: parent
        anchors.margins: 6
        source: Consoles
        consoleId: root.current
        focus: true
        foreground: Theme.terminalText
        background: Theme.terminalBg
        selectionColor: Theme.terminalSelection
        fontSize: 10
    }
    RowLayout {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 4
        AppButton {
            visible: root.exited
            implicitHeight: 28
            font.pixelSize: Theme.fontCaption
            text: qsTr("Abrir de novo")
            onClicked: {
                root.closeAll()
                root.ensure()
            }
        }
    }
}
