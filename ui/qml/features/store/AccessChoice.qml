import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Quanto um conector pode fazer: só ler, ou também escrever (sempre com confirmação).
RowLayout {
    id: root
    property string value: "read"
    signal picked(string value)
    spacing: Theme.pad

    component Choice: AbstractButton {
        id: choice
        property string key
        property string heading
        property string detail
        readonly property bool chosen: root.value === key
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.fillHeight: true
        implicitHeight: body.implicitHeight + 24
        hoverEnabled: true
        Accessible.name: heading
        onClicked: root.picked(key)
        background: Rectangle {
            radius: Theme.radius
            color: choice.chosen ? Theme.raised : choice.hovered ? Theme.hover : "transparent"
            border.width: choice.chosen ? 2 : 1
            border.color: choice.chosen ? Theme.accent : Theme.borderStrong
        }
        contentItem: ColumnLayout {
            id: body
            spacing: 2
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                text: choice.heading
                color: Theme.text
                font.pixelSize: Theme.fontChat
                font.weight: Font.DemiBold
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                text: choice.detail
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
            }
        }
    }

    Choice {
        key: "read"
        heading: qsTr("Só leitura")
        detail: qsTr("Buscar e ler. Nada é criado nem alterado.")
    }
    Choice {
        key: "write"
        heading: qsTr("Leitura e escrita")
        detail: qsTr("Também criar e alterar, sempre com a sua confirmação.")
    }
}
