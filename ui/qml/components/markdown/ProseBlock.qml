import QtQuick
import Zabot

// Texto corrido ou título, em HTML restrito que o núcleo já entrega escapado.
TextEdit {
    id: root
    property var block: ({})
    property color textColor: Theme.text
    property int fontSize: Theme.fontTitle
    readonly property int level: block.level || 0

    text: block.html || ""
    textFormat: TextEdit.RichText
    wrapMode: TextEdit.Wrap
    readOnly: true
    selectByMouse: true
    color: root.textColor
    selectionColor: Theme.accent
    selectedTextColor: Theme.accentText
    palette.link: Theme.unread
    font.pixelSize: level === 1 ? root.fontSize + 6
                  : level === 2 ? root.fontSize + 4
                  : level === 3 ? root.fontSize + 2
                  : root.fontSize
    font.weight: level > 0 ? Font.DemiBold : Font.Normal
    topPadding: level > 0 ? 4 : 0

    HoverHandler {
        cursorShape: root.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.IBeamCursor
    }
}
