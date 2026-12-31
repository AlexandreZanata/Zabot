import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "DevLabels.js" as Labels

// What the session changed: the files, the diff of each one, and the way back to an earlier point.
Item {
    id: root
    property string sessionId
    property var info: ({})
    property var files: []
    property int turns: 0
    property string chosen: ""
    property var lines: []
    property bool loading: false

    function reload() {
        if (!visible || sessionId === "")
            return
        loading = true
        const asked = sessionId
        Dev.call(root, "sessions/changes", { session_id: asked }, (ok, r, error) => {
            if (asked !== root.sessionId)
                return
            loading = false
            files = ok ? r.files : []
            turns = ok && r.turns ? r.turns : 0
            if (chosen !== "" && !files.some(f => f.path === chosen))
                chosen = ""
            else if (chosen !== "")
                loadDiff()
        })
    }
    function loadDiff() {
        const path = chosen
        Dev.call(root, "sessions/diff", { session_id: sessionId, path: path }, (ok, r, error) => {
            if (path !== chosen)
                return
            const all = ok ? r.diff.split("\n") : [error]
            // The header lines of git repeat the name of the file.
            const start = all.findIndex(l => l.startsWith("@@"))
            lines = (start > 0 ? all.slice(start) : all).slice(0, 5000)
        })
    }
    onSessionIdChanged: {
        files = []
        chosen = ""
        reload()
    }
    onVisibleChanged: reload()
    onChosenChanged: {
        lines = []
        if (chosen !== "")
            loadDiff()
    }
    Component.onCompleted: reload()
    Connections {
        target: Dev
        function onEvent(type, sessionId, payload) {
            if (sessionId === root.sessionId && (type === "dev.changes_updated" || type === "dev.session_changed"))
                refreshTimer.restart()
        }
    }
    Timer {
        id: refreshTimer
        interval: 300
        onTriggered: root.reload()
    }

    ConfirmDialog {
        id: undoDialog
        heading: payload && payload.turn > 0 ? qsTr("Voltar ao fim da rodada %1?").arg(payload.turn) : qsTr("Desfazer tudo desta sessão?")
        message: qsTr("Os arquivos voltam ao que eram. O estado de agora fica guardado em uma referência do git, para o caso de você mudar de ideia.")
        confirmText: qsTr("Desfazer")
        destructive: true
        onConfirmed: data => Dev.call(root, "sessions/undo", { session_id: root.sessionId, turn: data.turn })
    }
    AppMenu {
        id: undoMenu
        implicitWidth: 260
        Instantiator {
            model: Math.max(0, Math.min(12, root.turns - 1))
            delegate: AppMenuItem {
                required property int index
                readonly property int turn: root.turns - 1 - index
                iconName: "undo"
                text: qsTr("Fim da rodada %1").arg(turn)
                onTriggered: undoDialog.ask({ turn: turn })
            }
            onObjectAdded: (index, object) => undoMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => undoMenu.removeItem(object)
        }
        AppMenuItem {
            iconName: "trash"
            text: qsTr("Desfazer tudo")
            onTriggered: undoDialog.ask({ turn: 0 })
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 8
            Layout.preferredHeight: 40
            Layout.fillHeight: false
            visible: root.files.length > 0
            spacing: 8
            IconButton {
                visible: root.chosen !== ""
                iconName: "back"
                tip: qsTr("Voltar à lista")
                onClicked: root.chosen = ""
            }
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: root.chosen !== "" ? root.chosen
                      : (root.files.length === 1 ? qsTr("1 arquivo") : qsTr("%1 arquivos").arg(root.files.length))
                color: Theme.secondary
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideMiddle
            }
            AppButton {
                id: undoButton
                visible: root.chosen === ""
                implicitHeight: 28
                leftPadding: 10
                rightPadding: 10
                font.pixelSize: Theme.fontCaption
                kind: "ghost"
                iconName: "undo"
                text: qsTr("Desfazer")
                enabled: !Labels.busy(root.info.state)
                onClicked: undoMenu.popup(undoButton, undoButton.width - undoMenu.width, undoButton.height)
            }
        }

        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.chosen === ""
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.files
            ScrollBar.vertical: ScrollBar {}
            delegate: AbstractButton {
                id: file
                required property var modelData
                width: ListView.view.width
                implicitHeight: 34
                hoverEnabled: true
                Accessible.name: modelData.path
                onClicked: root.chosen = modelData.path
                background: Rectangle {
                    color: file.hovered ? Theme.hover : "transparent"
                }
                contentItem: RowLayout {
                    spacing: 8
                    Text {
                        Layout.leftMargin: 14
                        Layout.preferredWidth: 14
                        text: file.modelData.status === "A" ? "A" : file.modelData.status === "D" ? "D" : "M"
                        color: file.modelData.status === "A" ? Theme.success : file.modelData.status === "D" ? Theme.danger : Theme.warning
                        font.family: Theme.mono
                        font.pixelSize: Theme.fontCaption
                        font.weight: Font.Bold
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: file.modelData.path
                        color: Theme.text
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideLeft
                    }
                    Text {
                        visible: !file.modelData.binary
                        text: "+" + file.modelData.added
                        color: Theme.success
                        font.pixelSize: Theme.fontCaption
                    }
                    Text {
                        Layout.rightMargin: 14
                        text: file.modelData.binary ? qsTr("binário") : "−" + file.modelData.removed
                        color: file.modelData.binary ? Theme.faint : Theme.danger
                        font.pixelSize: Theme.fontCaption
                    }
                }
            }
        }

        ListView {
            id: diff
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.chosen !== ""
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.lines
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                required property string modelData
                readonly property string mark: modelData.charAt(0)
                readonly property bool part: modelData.startsWith("@@")
                width: diff.width
                implicitHeight: line.implicitHeight + (part ? 8 : 2)
                color: mark === "+" ? Qt.rgba(Theme.success.r, Theme.success.g, Theme.success.b, 0.12)
                     : mark === "-" ? Qt.rgba(Theme.danger.r, Theme.danger.g, Theme.danger.b, 0.12) : part ? Theme.surface : "transparent"
                Text {
                    id: line
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 20
                    textFormat: Text.PlainText
                    text: modelData === "" ? " " : modelData
                    color: part ? Theme.muted : Theme.text
                    font.family: Theme.mono
                    font.pixelSize: Theme.fontCaption
                    wrapMode: Text.WrapAnywhere
                }
            }
        }
    }
    Text {
        anchors.centerIn: parent
        width: parent.width - 40
        visible: root.files.length === 0
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: root.loading ? qsTr("Lendo as alterações") : qsTr("Nenhuma alteração para entregar.")
        color: Theme.muted
        font.pixelSize: Theme.fontSmall
    }
}
