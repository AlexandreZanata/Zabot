import QtQuick
import Zabot

// Selo "✓ Ativo" da conta em uso na tela de contas (DEC-229).
Rectangle {
    id: root
    implicitWidth: content.implicitWidth + 16
    implicitHeight: 22
    radius: height / 2
    color: Qt.rgba(Theme.success.r, Theme.success.g, Theme.success.b, 0.14)
    Accessible.role: Accessible.StaticText
    Accessible.name: qsTr("Ativo")
    Row {
        id: content
        anchors.centerIn: parent
        spacing: 4
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: "check"
            size: 12
            color: Theme.success
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: qsTr("Ativo")
            color: Theme.success
            font.pixelSize: Theme.fontCaption
            font.weight: Font.DemiBold
        }
    }
}
