import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// As memórias do bot: frases duráveis que o dono escreve ou que o próprio bot anota na conversa.
Item {
    id: root
    property string title: "Memórias"
    property string botId: ""
    readonly property var notes: {
        Knowledge.revision
        return Knowledge.notes(botId)
    }

    function add() {
        const text = field.text.trim()
        if (text === "")
            return
        Knowledge.addNote(botId, text)
        field.text = ""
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
            text: qsTr("O que o agente leva de uma conversa para a outra. Ele anota sozinho quando aprende algo durável; você pode acrescentar e apagar.")
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.gap
            AppTextField {
                id: field
                Layout.fillWidth: true
                placeholderText: qsTr("Ex.: Prefiro relatórios em PDF.")
                maximumLength: 600
                onAccepted: root.add()
            }
            AppButton {
                text: qsTr("Adicionar")
                enabled: field.text.trim() !== ""
                onClicked: root.add()
            }
        }
        Text {
            textFormat: Text.PlainText
            visible: root.notes.length === 0
            Layout.fillWidth: true
            Layout.topMargin: 24
            horizontalAlignment: Text.AlignHCenter
            color: Theme.faint
            font.pixelSize: Theme.fontBody
            text: qsTr("Nenhuma memória ainda.")
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 6
            model: root.notes
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            delegate: Rectangle {
                id: card
                required property var modelData
                width: ListView.view.width
                height: body.implicitHeight + 20
                radius: Theme.radiusSmall
                color: Theme.surface
                border.width: 1
                border.color: Theme.border
                HoverHandler {
                    id: hover
                }
                ColumnLayout {
                    id: body
                    x: 12
                    y: 10
                    width: parent.width - 24 - 30
                    spacing: 4
                    Text {
                        Layout.fillWidth: true
                        text: card.modelData.text
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: (card.modelData.byBot ? "Anotada pelo agente" : "Escrita por você") + "  ·  " + card.modelData.time
                        color: Theme.faint
                        font.pixelSize: Theme.fontSmall
                    }
                }
                IconButton {
                    anchors.right: parent.right
                    anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    opacity: hover.hovered || activeFocus ? 1 : 0.35
                    iconName: "trash"
                    iconSize: 16
                    tip: qsTr("Esquecer")
                    onClicked: Knowledge.removeNote(root.botId, card.modelData.key)
                }
            }
        }
    }
}