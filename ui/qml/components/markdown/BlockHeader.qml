import QtQuick
import Zabot

// Faixa de cima de um bloco emoldurado: o rótulo à esquerda, um aviso discreto ao lado e, à
// direita, os botões que o bloco declarar dentro dela.
Item {
    id: root
    property string label
    property string notice
    default property alias actions: tools.data

    implicitHeight: 32

    Text {
        id: name
        anchors.left: parent.left
        anchors.leftMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        text: root.label
        textFormat: Text.PlainText
        color: Theme.muted
        font.pixelSize: Theme.fontSmall
    }
    Text {
        anchors.left: name.right
        anchors.leftMargin: 10
        anchors.right: tools.left
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        visible: root.notice !== ""
        text: root.notice
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: Theme.faint
        font.pixelSize: Theme.fontSmall
    }
    Row {
        id: tools
        anchors.right: parent.right
        anchors.rightMargin: 4
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
    }
}
