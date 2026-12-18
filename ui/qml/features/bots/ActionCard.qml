import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Cartão de ação do zabot (DEC-243, DEC-244): "Tentar de novo" com os outros modelos, e "O agente
// parou antes de terminar o pedido". Cada opção é um botão; a primeira é a principal. Não prende
// a conversa: escrever uma mensagem nova também o fecha.
Rectangle {
    id: root
    property string question: ""
    property var options: []
    property bool active: true
    signal answered(int index)
    signal skipped

    radius: Theme.radiusBubble
    color: Theme.surface
    implicitHeight: column.implicitHeight + 32

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 18
        anchors.topMargin: 16
        spacing: 10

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
                tip: qsTr("Dispensar")
                enabled: root.active
                onClicked: root.skipped()
            }
        }

        // A explicação da primeira opção (o que falta, ou com que modelo vai de novo).
        Text {
            Layout.fillWidth: true
            visible: text !== ""
            text: root.options.length > 0 ? (root.options[0].description || "") : ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: Theme.muted
            font.pixelSize: Theme.fontChat
        }

        Flow {
            Layout.fillWidth: true
            Layout.topMargin: 4
            spacing: 8
            Repeater {
                model: root.options
                AppButton {
                    required property var modelData
                    required property int index
                    text: modelData.label
                    kind: index === 0 ? "primary" : "secondary"
                    enabled: root.active
                    ToolTip.visible: hovered && index > 0 && (modelData.description || "") !== ""
                    ToolTip.delay: 600
                    ToolTip.text: modelData.description || ""
                    onClicked: root.answered(index)
                }
            }
        }
    }
}
