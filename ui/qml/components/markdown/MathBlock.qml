import QtQuick
import Zabot

// Fórmula em bloco (`$$...$$` ou cerca `math`). O núcleo converte o LaTeX comum para texto com
// sobrescritos e subscritos; o que ele não converte aparece como TeX, em bloco próprio.
Item {
    id: root
    property var block: ({})
    property color textColor: Theme.text
    property int fontSize: Theme.fontTitle

    readonly property string html: block.html || ""
    readonly property bool converted: html !== ""

    implicitWidth: converted ? formula.implicitWidth + 24 : Math.max(pane.natural + 28, 220)
    implicitHeight: converted ? formula.implicitHeight + 12 : frame.height

    TextEdit {
        id: formula
        visible: root.converted
        x: 12
        y: 6
        width: parent.width - 24
        text: root.html
        textFormat: TextEdit.RichText
        wrapMode: TextEdit.Wrap
        horizontalAlignment: TextEdit.AlignHCenter
        readOnly: true
        selectByMouse: true
        color: root.textColor
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentText
        font.pixelSize: root.fontSize + 2
    }
    Rectangle {
        id: frame
        visible: !root.converted
        width: parent.width
        height: head.height + pane.height + 12
        radius: Theme.radius
        color: Theme.sheet
        border.width: 1
        border.color: Theme.border
        BlockHeader {
            id: head
            width: parent.width
            label: qsTr("fórmula (TeX)")
            CopyButton {
                payload: root.block.tex || ""
            }
        }
        CodePane {
            id: pane
            anchors.top: head.bottom
            x: 14
            width: parent.width - 28
            height: implicitHeight
            text: root.block.tex || ""
            fontSize: root.fontSize - 2
        }
    }
}
