import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Linha de uma lista de configurações: ícone, rótulo, valor atual e a seta de "abrir".
AbstractButton {
    id: root
    property string iconName: ""
    property string label: ""
    property string value: ""
    property bool chevron: true

    hoverEnabled: true
    implicitHeight: 52
    leftPadding: 14
    rightPadding: 10
    Accessible.name: label + (value !== "" ? ": " + value : "")

    background: Rectangle {
        radius: Theme.radiusSmall
        color: root.down ? Theme.pressed : root.hovered ? Theme.hover : "transparent"
    }
    contentItem: RowLayout {
        spacing: 12
        Icon {
            visible: root.iconName !== ""
            name: root.iconName
            size: 18
            color: Theme.muted
        }
        Text {
            textFormat: Text.PlainText
            text: root.label
            color: Theme.text
            font.pixelSize: Theme.fontChat
            font.weight: Font.Medium
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.value
            color: Theme.muted
            font.pixelSize: Theme.fontBody
            horizontalAlignment: Text.AlignRight
            elide: Text.ElideRight
        }
        Icon {
            visible: root.chevron
            name: "chevron-right"
            size: 16
            color: Theme.faint
        }
    }
}