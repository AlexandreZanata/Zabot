import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Uma aba da barra do topo. A principal mostra o avatar e o nome do agente; as outras, um tópico:
// pontos enquanto o agente trabalha nele, um ponto de aviso quando ele espera o dono, e o "×" ao
// passar o mouse.
AbstractButton {
    id: root
    property bool main: false
    property bool selected: false
    property bool busy: false
    property bool waiting: false
    property string title: ""
    property string avatarIcon: "flabot"
    property string avatarColor: ""
    signal closed

    readonly property bool closable: !main
    hoverEnabled: true
    implicitHeight: 36
    leftPadding: 12
    rightPadding: closable ? 8 : 12
    Accessible.name: title

    background: Rectangle {
        radius: Theme.radius
        color: root.selected ? Theme.bg : root.hovered ? Theme.raised : "transparent"
        // Só os cantos de cima arredondados: a aba encosta no painel.
        Rectangle {
            visible: root.selected
            anchors.bottom: parent.bottom
            width: parent.width
            height: parent.radius
            color: parent.color
        }
    }

    contentItem: RowLayout {
        spacing: 8
        Avatar {
            visible: root.main
            size: 20
            icon: root.avatarIcon
            color: root.avatarColor
        }
        Item {
            visible: !root.main
            implicitWidth: 18
            implicitHeight: 18
            TypingDots {
                anchors.centerIn: parent
                visible: root.busy
                running: root.busy
                dot: 3
            }
            Icon {
                anchors.centerIn: parent
                visible: !root.busy
                name: "branch"
                size: 16
                color: root.selected ? Theme.secondary : Theme.muted
            }
            Rectangle {
                visible: root.waiting && !root.selected
                anchors.right: parent.right
                anchors.top: parent.top
                width: 7
                height: 7
                radius: 4
                color: Theme.unread
            }
        }
        Text {
            textFormat: Text.PlainText
            text: root.title !== "" ? root.title : "Novo tópico"
            color: root.selected ? Theme.text : Theme.secondary
            font.pixelSize: Theme.fontTitle
            font.weight: root.selected ? Font.DemiBold : Font.Medium
            elide: Text.ElideRight
            Layout.maximumWidth: 180
        }
        IconButton {
            visible: root.closable
            opacity: root.hovered || root.selected ? 1 : 0
            implicitWidth: 22
            implicitHeight: 22
            iconName: "close"
            iconSize: 12
            tip: qsTr("Fechar a aba")
            onClicked: root.closed()
        }
    }
}
