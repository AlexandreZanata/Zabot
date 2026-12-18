import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Uma opção de escolha única dentro de um `SettingCard`: título, explicação e a marca da escolhida.
AbstractButton {
    id: root
    property string label: ""
    property string hint: ""
    property bool chosen: false

    hoverEnabled: true
    implicitHeight: body.implicitHeight + 2 * Theme.pad
    leftPadding: Theme.pad + 2
    rightPadding: Theme.pad
    Accessible.role: Accessible.RadioButton
    Accessible.name: label
    Accessible.checked: chosen

    background: Rectangle {
        radius: Theme.radiusSmall
        color: root.down ? Theme.pressed : root.hovered ? Theme.hover : "transparent"
    }
    contentItem: RowLayout {
        spacing: Theme.pad
        ColumnLayout {
            id: body
            Layout.fillWidth: true
            spacing: 2
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.label
                color: Theme.text
                font.pixelSize: Theme.fontChat
                font.weight: Font.Medium
                wrapMode: Text.Wrap
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: root.hint !== ""
                text: root.hint
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
            }
        }
        Icon {
            opacity: root.chosen ? 1 : 0
            name: "check"
            size: 18
            color: Theme.accent
        }
    }
}
