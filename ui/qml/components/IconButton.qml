import QtQuick
import QtQuick.Controls
import Zabot

// Botão só com ícone; `tip` vira dica ao passar o mouse.
AbstractButton {
    id: root
    property string iconName
    property string tip
    property bool active: false
    property color tint: Theme.muted
    property int iconSize: 18
    property int corner: Theme.radiusSmall

    implicitWidth: 32
    implicitHeight: 32
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    Accessible.name: tip

    ToolTip.visible: tip !== "" && hovered
    ToolTip.text: tip
    ToolTip.delay: 600

    background: Rectangle {
        radius: root.corner
        color: root.down ? Theme.pressed : root.active ? Theme.hover : root.hovered ? Theme.raised : "transparent"
        border.width: root.visualFocus ? 1 : 0
        border.color: Theme.muted
    }
    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            name: root.iconName
            size: root.iconSize
            color: root.enabled ? (root.hovered || root.active ? Theme.text : root.tint) : Theme.faint
        }
    }
}
