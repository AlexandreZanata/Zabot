import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Habilidades do bot: quais da biblioteca ele usa, e o atalho para criar ou editar uma.
Item {
    id: root
    property string title: "Habilidades"
    property string botId: ""
    readonly property var bot: {
        Bots.revision
        return Bots.bot(botId)
    }
    readonly property var assigned: bot.skills || []
    readonly property var library: Knowledge.skills

    function toggle(id, on) {
        const next = assigned.filter(s => s !== id)
        if (on)
            next.push(id)
        Bots.patch(botId, { skills: next })
    }

    function edit(id) {
        const page = root.StackView.view.push(editor, { skillId: id })
        page.done.connect(function (saved) {
            root.StackView.view.pop()
            // Habilidade recém-criada aqui já nasce atribuída a este agente.
            if (id === "" && saved !== "")
                root.toggle(saved, true)
        })
    }

    Component {
        id: editor
        SkillEditor {}
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.pad
        spacing: Theme.gap

        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.muted
            font.pixelSize: Theme.fontSmall
            text: qsTr("Uma habilidade é um passo a passo que o agente abre quando a tarefa combina. Funciona com qualquer modelo.")
        }
        Text {
            textFormat: Text.PlainText
            visible: root.library.length === 0
            Layout.fillWidth: true
            Layout.topMargin: 24
            horizontalAlignment: Text.AlignHCenter
            color: Theme.faint
            font.pixelSize: Theme.fontBody
            text: qsTr("A biblioteca está vazia.")
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 6
            model: root.library
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                id: card
                required property var modelData
                readonly property bool on: root.assigned.indexOf(modelData.id) >= 0
                width: ListView.view.width
                height: Math.max(56, info.implicitHeight + 20)
                radius: Theme.radiusSmall
                color: Theme.surface
                border.width: 1
                border.color: card.on ? Theme.borderStrong : Theme.border
                ColumnLayout {
                    id: info
                    x: 12
                    y: 10
                    width: parent.width - 24 - 96
                    spacing: 2
                    Text {
                        Layout.fillWidth: true
                        text: card.modelData.name
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: Theme.text
                        font.pixelSize: Theme.fontChat
                        font.weight: Font.Medium
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: text !== ""
                        text: card.modelData.description
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        color: Theme.muted
                        font.pixelSize: Theme.fontSmall
                    }
                }
                IconButton {
                    anchors.right: toggle.left
                    anchors.verticalCenter: parent.verticalCenter
                    iconName: "edit"
                    iconSize: 16
                    tip: qsTr("Editar")
                    onClicked: root.edit(card.modelData.id)
                }
                Switch {
                    id: toggle
                    anchors.right: parent.right
                    anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    checked: card.on
                    Accessible.name: "Usar " + card.modelData.name
                    onToggled: root.toggle(card.modelData.id, checked)
                }
            }
        }
        AppButton {
            Layout.fillWidth: true
            text: qsTr("Criar habilidade")
            iconName: "plus"
            onClicked: root.edit("")
        }
    }
}