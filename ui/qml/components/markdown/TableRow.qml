import QtQuick
import Zabot

// Uma linha de tabela: as células têm a mesma largura e a altura da mais alta.
Row {
    id: root
    property var cells: []
    property var aligns: []
    property bool heading: false
    property real cellWidth: 120
    property color textColor: Theme.text
    property int fontSize: Theme.fontBody
    signal linkActivated(string link)

    readonly property real tall: {
        let h = 0
        for (let i = 0; i < items.count; ++i) {
            const item = items.itemAt(i)
            if (item)
                h = Math.max(h, item.natural)
        }
        return h
    }

    Repeater {
        id: items
        model: root.cells
        Rectangle {
            id: cell
            required property var modelData
            required property int index
            readonly property real natural: body.implicitHeight + 16
            readonly property string align: root.aligns[index] || "left"
            width: root.cellWidth
            height: root.tall
            color: root.heading ? Theme.raised : "transparent"
            Rectangle {
                visible: !root.heading
                width: parent.width
                height: 1
                color: Theme.border
            }
            Text {
                id: body
                x: 10
                y: 8
                width: parent.width - 20
                text: cell.modelData
                textFormat: Text.RichText
                wrapMode: Text.Wrap
                horizontalAlignment: cell.align === "right" ? Text.AlignRight
                                   : cell.align === "center" ? Text.AlignHCenter
                                   : Text.AlignLeft
                color: root.textColor
                linkColor: Theme.unread
                font.pixelSize: root.fontSize
                font.weight: root.heading ? Font.DemiBold : Font.Normal
                onLinkActivated: link => root.linkActivated(link)
            }
        }
    }
}
