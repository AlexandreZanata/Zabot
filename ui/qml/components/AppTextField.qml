import QtQuick
import QtQuick.Controls
import Zabot

TextField {
    id: root
    implicitHeight: 40
    color: Theme.text
    placeholderTextColor: Theme.placeholder
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    font.pixelSize: Theme.fontTitle
    leftPadding: 16
    rightPadding: 16
    background: Rectangle {
        radius: Theme.radius
        color: Theme.surface
        border.width: 1
        border.color: root.activeFocus ? Theme.faint : Theme.border
    }
}
