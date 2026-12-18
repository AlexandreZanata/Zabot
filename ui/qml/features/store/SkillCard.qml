import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models
import Zabot

// Uma habilidade na loja. Da biblioteca: editar e atribuir a agentes. Do catálogo: adicionar.
Rectangle {
    id: root
    property var skill: ({})
    property var bots: []
    property bool installed: false
    signal edit
    signal install
    signal assign(string botId, bool on)

    readonly property var users: bots.filter(b => (b.skills || []).indexOf(skill.id) >= 0)

    implicitHeight: Math.max(72, info.implicitHeight + 28)
    radius: Theme.radius
    color: Theme.surface
    border.width: 1
    border.color: Theme.border

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 12
        spacing: Theme.pad

        Rectangle {
            implicitWidth: 40
            implicitHeight: 40
            radius: Theme.radiusSmall
            color: Theme.sheet
            Icon {
                anchors.centerIn: parent
                name: "book"
                size: 20
                color: Theme.muted
            }
        }
        ColumnLayout {
            id: info
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                spacing: 8
                Text {
                    text: root.skill.name || ""
                    textFormat: Text.PlainText
                    color: Theme.text
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                    Layout.maximumWidth: 420
                }
                Chip {
                    visible: (root.skill.category || "") !== ""
                    text: root.skill.category || ""
                }
            }
            Text {
                Layout.fillWidth: true
                visible: text !== ""
                text: root.skill.description || ""
                textFormat: Text.PlainText
                color: Theme.muted
                font.pixelSize: Theme.fontBody
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            Text {
                Layout.fillWidth: true
                visible: root.installed
                text: root.users.length === 0 ? "Nenhum agente usa" : "Em uso por " + root.users.map(b => b.name).join(", ")
                textFormat: Text.PlainText
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
                elide: Text.ElideRight
            }
        }
        AppButton {
            visible: !root.installed
            implicitHeight: 32
            text: qsTr("Adicionar")
            onClicked: root.install()
        }
        IconButton {
            visible: root.installed
            iconName: "edit"
            tip: qsTr("Editar")
            onClicked: root.edit()
        }
        AppButton {
            id: assignButton
            visible: root.installed
            implicitHeight: 32
            text: qsTr("Atribuir")
            iconName: "bot"
            enabled: root.bots.length > 0
            onClicked: assignMenu.popup(assignButton, assignButton.width - assignMenu.width, assignButton.height + 6)
            AppMenu {
                id: assignMenu
                implicitWidth: 260
                Instantiator {
                    model: root.bots
                    delegate: AppMenuItem {
                        required property var modelData
                        readonly property bool on: (modelData.skills || []).indexOf(root.skill.id) >= 0
                        text: modelData.name
                        chosen: on
                        onTriggered: root.assign(modelData.botId, !on)
                    }
                    onObjectAdded: (index, object) => assignMenu.insertItem(index, object)
                    onObjectRemoved: (index, object) => assignMenu.removeItem(object)
                }
            }
        }
    }
}
