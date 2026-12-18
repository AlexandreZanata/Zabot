import QtQuick
import Zabot

// Paleta de cores em duas fileiras. `picked(cor)` sai ao clicar.
Grid {
    id: root
    property string value: ""
    property int swatch: 20
    signal picked(string color)

    columns: 9
    columnSpacing: 20
    rowSpacing: 20

    Repeater {
        model: Avatars.palette
        Item {
            id: cell
            required property string modelData
            readonly property bool chosen: root.value.toLowerCase() === modelData
            width: root.swatch
            height: root.swatch

            Rectangle {
                anchors.centerIn: parent
                width: root.swatch + 10
                height: width
                radius: width / 2
                color: "transparent"
                border.width: 2
                border.color: Theme.unread
                visible: cell.chosen
            }
            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: cell.modelData
                scale: area.containsMouse && !cell.chosen ? 1.15 : 1
                Behavior on scale {
                    enabled: !Theme.still
                    NumberAnimation {
                        duration: 90
                    }
                }
            }
            MouseArea {
                id: area
                anchors.fill: parent
                anchors.margins: -6
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.picked(cell.modelData)
            }
        }
    }
}
