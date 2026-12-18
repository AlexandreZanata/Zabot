import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Novo canal (DEC-180): título, os agentes do elenco e o dono da tarefa. `start()` abre; com o
// canal criado, `made(id)` devolve o canal para a janela abrir.
Popup {
    id: root
    signal made(string id)

    property var chosen: []
    property string taskOwner: ""
    property bool busy: false
    readonly property var everyone: Bots.everyone().filter(b => b.botId !== undefined)

    function start() {
        title.text = ""
        chosen = []
        taskOwner = ""
        busy = false
        open()
    }

    function toggle(id) {
        const at = chosen.indexOf(id)
        const next = chosen.slice()
        if (at >= 0)
            next.splice(at, 1)
        else if (next.length < Rooms.maxMembers)
            next.push(id)
        chosen = next
        if (chosen.indexOf(taskOwner) < 0)
            taskOwner = chosen.length > 0 ? chosen[0] : ""
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(520, parent ? parent.width - 48 : 520)
    height: Math.min(640, parent ? parent.height - 48 : 640)
    modal: true
    focus: true
    padding: Theme.padLarge
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onOpened: title.forceActiveFocus()

    Connections {
        target: Rooms
        function onCreated(id) {
            if (!root.busy)
                return
            root.busy = false
            root.close()
            root.made(id)
        }
        function onFailed() {
            root.busy = false
        }
    }

    Overlay.modal: Rectangle {
        color: Theme.scrim
    }
    background: Rectangle {
        radius: Theme.radiusLarge
        color: Theme.bg
        border.width: 1
        border.color: Theme.borderStrong
    }
    contentItem: ColumnLayout {
        spacing: Theme.pad
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Novo canal")
            color: Theme.text
            font.pixelSize: Theme.fontHeading
            font.weight: Font.DemiBold
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Vários agentes com um histórico comum. Você escreve e menciona quem deve agir com @nome; um agente de cada vez fica com a vez e pode passá-la a outro.")
            color: Theme.muted
            font.pixelSize: Theme.fontBody
            wrapMode: Text.Wrap
        }
        AppTextField {
            id: title
            Layout.fillWidth: true
            placeholderText: qsTr("Nome do canal")
            maximumLength: 80
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Agentes (%1 de no máximo %2)").arg(root.chosen.length).arg(Rooms.maxMembers)
            color: Theme.secondary
            font.pixelSize: Theme.fontSmall
            font.weight: Font.DemiBold
        }
        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: root.everyone
            boundsBehavior: Flickable.StopAtBounds
            ScrollIndicator.vertical: ScrollIndicator {}
            delegate: AbstractButton {
                id: row
                required property var modelData
                readonly property bool picked: root.chosen.indexOf(modelData.botId) >= 0
                readonly property bool leads: root.taskOwner === modelData.botId
                width: ListView.view.width
                implicitHeight: 44
                hoverEnabled: true
                Accessible.role: Accessible.CheckBox
                Accessible.name: modelData.name
                Accessible.checked: picked
                onClicked: root.toggle(modelData.botId)
                background: Rectangle {
                    radius: Theme.radiusSmall
                    color: row.hovered ? Theme.hover : "transparent"
                }
                contentItem: RowLayout {
                    spacing: Theme.gap
                    Rectangle {
                        Layout.leftMargin: 8
                        implicitWidth: 18
                        implicitHeight: 18
                        radius: 4
                        color: row.picked ? Theme.accent : "transparent"
                        border.width: row.picked ? 0 : 1
                        border.color: Theme.borderStrong
                        Icon {
                            anchors.centerIn: parent
                            visible: row.picked
                            name: "check"
                            size: 14
                            color: Theme.accentText
                        }
                    }
                    Avatar {
                        size: 28
                        icon: row.modelData.icon || "flabot"
                        color: row.modelData.color || ""
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: row.modelData.name
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                        elide: Text.ElideRight
                    }
                    AppButton {
                        visible: row.picked
                        kind: row.leads ? "accent" : "ghost"
                        implicitHeight: 28
                        leftPadding: 10
                        rightPadding: 10
                        font.pixelSize: Theme.fontCaption
                        text: row.leads ? qsTr("Dono da tarefa") : qsTr("Tornar dono")
                        Accessible.name: qsTr("Tornar %1 dono da tarefa").arg(row.modelData.name)
                        onClicked: root.taskOwner = row.modelData.botId
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                anchors.centerIn: parent
                width: parent.width - 32
                visible: list.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Crie um agente antes de abrir um canal.")
                color: Theme.faint
                font.pixelSize: Theme.fontBody
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.gap
            Item {
                Layout.fillWidth: true
            }
            AppButton {
                text: qsTr("Cancelar")
                kind: "ghost"
                onClicked: root.close()
            }
            AppButton {
                text: root.busy ? qsTr("Criando…") : qsTr("Criar canal")
                kind: "primary"
                enabled: !root.busy && title.text.trim() !== "" && root.chosen.length > 0
                onClicked: {
                    root.busy = true
                    Rooms.create(title.text.trim(), root.chosen, root.taskOwner)
                }
            }
        }
    }
}
