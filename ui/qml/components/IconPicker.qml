import QtQuick
import Zabot

// Fileira dos ícones de avatar. O escolhido aparece na cor do bot; os outros, na cor original.
Row {
    id: root
    property string value: "flabot"
    property string color: ""
    signal picked(string icon)

    spacing: 6

    Repeater {
        model: Avatars.icons
        Rectangle {
            id: cell
            required property string modelData
            readonly property bool chosen: root.value === modelData
            width: 40
            height: 40
            radius: Theme.radius
            color: chosen ? Theme.hover : area.containsMouse ? Theme.raised : "transparent"
            border.width: chosen ? 2 : 0
            border.color: Theme.unread

            Avatar {
                anchors.centerIn: parent
                size: 28
                icon: cell.modelData
                color: cell.chosen ? root.color : ""
            }
            MouseArea {
                id: area
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.picked(cell.modelData)
            }
        }
    }
}
