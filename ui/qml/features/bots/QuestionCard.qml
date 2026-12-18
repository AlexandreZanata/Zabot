import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "Labels.js" as Labels

// Cartão de pergunta do bot: opções com letra, "Outra coisa" (resposta livre), Pular e Concluído.
Rectangle {
    id: root
    property string question: ""
    property var options: []
    property bool active: true
    property int selected: -1
    signal answered(int index)
    signal skipped
    signal other

    radius: Theme.radiusBubble
    color: Theme.surface
    implicitHeight: column.implicitHeight + 36

    function confirm() {
        if (selected >= 0 && active)
            answered(selected)
    }

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 20
        anchors.topMargin: 18
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Text {
                Layout.fillWidth: true
                text: root.question
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Theme.text
                font.pixelSize: Theme.fontTitle
                font.weight: Font.DemiBold
                lineHeight: 1.25
            }
            IconButton {
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: -6
                Layout.rightMargin: -8
                iconName: "close"
                iconSize: 16
                tip: qsTr("Pular")
                enabled: root.active
                onClicked: root.skipped()
            }
        }

        Repeater {
            model: root.options
            AbstractButton {
                id: option
                required property var modelData
                required property int index
                readonly property bool chosen: root.selected === index
                Layout.fillWidth: true
                Layout.leftMargin: -8
                Layout.rightMargin: -8
                hoverEnabled: true
                enabled: root.active
                padding: 8
                onClicked: root.selected = chosen ? -1 : index
                onDoubleClicked: {
                    root.selected = index
                    root.confirm()
                }
                background: Rectangle {
                    radius: Theme.radius
                    color: option.chosen ? Theme.hover : option.hovered ? Theme.raised : "transparent"
                }
                contentItem: RowLayout {
                    spacing: 14
                    Rectangle {
                        Layout.alignment: Qt.AlignVCenter
                        width: 28
                        height: 28
                        radius: 7
                        color: option.chosen ? Theme.success : Theme.badge
                        Text {
                            textFormat: Text.PlainText
                            anchors.centerIn: parent
                            text: Labels.letter(option.index)
                            color: option.chosen ? Theme.textOnSuccess : Theme.badgeText
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.Bold
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: option.modelData.label
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: Theme.text
                            font.pixelSize: Theme.fontTitle
                            font.weight: Font.Medium
                        }
                        Text {
                            Layout.fillWidth: true
                            visible: text !== ""
                            text: option.modelData.description
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: Theme.muted
                            font.pixelSize: Theme.fontChat
                        }
                    }
                }
            }
        }

        // Resposta livre: leva o foco para o campo de mensagem.
        AbstractButton {
            id: free
            Layout.fillWidth: true
            Layout.leftMargin: -8
            Layout.rightMargin: -8
            hoverEnabled: true
            enabled: root.active
            padding: 8
            onClicked: root.other()
            background: Rectangle {
                radius: Theme.radius
                color: free.hovered ? Theme.raised : "transparent"
            }
            contentItem: RowLayout {
                spacing: 14
                Rectangle {
                    width: 28
                    height: 28
                    radius: 7
                    color: Theme.badge
                    Text {
                        textFormat: Text.PlainText
                        anchors.centerIn: parent
                        text: Labels.letter(root.options.length)
                        color: Theme.badgeText
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.Bold
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("Outra coisa")
                    color: Theme.muted
                    font.pixelSize: Theme.fontTitle
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 10
            Item {
                Layout.fillWidth: true
            }
            AppButton {
                text: qsTr("Pular")
                enabled: root.active
                onClicked: root.skipped()
            }
            AppButton {
                text: qsTr("Concluído")
                kind: "primary"
                enabled: root.active && root.selected >= 0
                onClicked: root.confirm()
            }
        }
    }
}
