import QtQuick
import QtQuick.Controls
import Zabot

// Área de texto com rolagem.
ScrollView {
    id: root
    property alias text: area.text
    property alias placeholder: area.placeholderText
    property alias area: area
    implicitHeight: 84
    clip: true

    background: Rectangle {
        radius: Theme.radius
        color: Theme.surface
        border.width: 1
        border.color: area.activeFocus ? Theme.faint : Theme.border
    }

    TextArea {
        id: area
        wrapMode: TextEdit.Wrap
        color: Theme.text
        placeholderTextColor: Theme.placeholder
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentText
        font.pixelSize: Theme.fontTitle
        leftPadding: 16
        rightPadding: 16
        topPadding: 12
        bottomPadding: 12
        background: null
    }
}
