import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Tópicos (conversas) com o agente aberto.
Item {
    id: root
    property string title: ""

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.pad
        spacing: Theme.gap

        AppButton {
            Layout.fillWidth: true
            text: qsTr("Nova conversa")
            iconName: "plus"
            onClicked: Chat.newTopic()
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: Chat.topics
            ScrollIndicator.vertical: ScrollIndicator {}
            delegate: ItemDelegate {
                id: row
                required property var modelData
                width: ListView.view.width
                implicitHeight: 52
                hoverEnabled: true
                onClicked: Chat.selectTopic(modelData.id)
                background: Rectangle {
                    radius: Theme.radiusSmall
                    color: Chat.topicId === row.modelData.id ? Theme.hover : row.hovered ? Theme.raised : "transparent"
                }
                contentItem: ColumnLayout {
                    spacing: 2
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: row.modelData.title
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                        elide: Text.ElideRight
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: row.modelData.updated
                        color: Theme.faint
                        font.pixelSize: Theme.fontSmall
                    }
                }
            }
        }
    }
}
