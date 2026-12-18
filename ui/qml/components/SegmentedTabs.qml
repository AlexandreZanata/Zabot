import QtQuick
import QtQuick.Controls
import Zabot

// Abas em pílula: `tabs` é `[{key, title, count?}]`, `current` a chave escolhida.
Row {
    id: root
    property var tabs: []
    property string current
    signal picked(string key)
    spacing: 6

    Repeater {
        model: root.tabs
        AbstractButton {
            id: tab
            required property var modelData
            readonly property bool chosen: modelData.key === root.current
            implicitHeight: 34
            leftPadding: 14
            rightPadding: 14
            hoverEnabled: true
            onClicked: root.picked(modelData.key)
            background: Rectangle {
                radius: height / 2
                color: tab.chosen ? Theme.primary : tab.hovered ? Theme.hover : Theme.surface
            }
            contentItem: Text {
                text: tab.modelData.title + (tab.modelData.count !== undefined ? "  " + tab.modelData.count : "")
                color: tab.chosen ? Theme.primaryText : Theme.text
                font.pixelSize: Theme.fontBody
                font.weight: Font.Medium
                verticalAlignment: Text.AlignVCenter
            }
        }
    }
}
