import QtQuick
import Zabot

// Bloco de código: rótulo da linguagem, botão de copiar e o texto com realce. Um bloco `diff`
// ganha as linhas `+` e `-` coloridas pelo mesmo caminho. Bloco com mais de `foldLines` linhas
// começa recolhido nas primeiras, com "Mostrar tudo" embaixo (DEC-133); copiar leva sempre o
// texto inteiro.
Rectangle {
    id: root
    property var block: ({})
    property int fontSize: Theme.fontTitle
    property int foldLines: 40
    readonly property string code: root.block.text || ""
    readonly property int lines: {
        let count = 1
        let at = root.code.indexOf("\n")
        while (at >= 0) {
            ++count
            at = root.code.indexOf("\n", at + 1)
        }
        return count
    }
    readonly property bool foldable: lines > foldLines
    property bool unfolded: false
    readonly property bool folded: foldable && !unfolded
    readonly property real foldHeight: pane.implicitHeight * foldLines / Math.max(1, lines)

    implicitWidth: Math.max(pane.natural + 28, 220)
    implicitHeight: head.height + pane.height + 12 + (toggle.visible ? toggle.height + 4 : 0)
    radius: Theme.radius
    color: Theme.sheet
    border.width: 1
    border.color: Theme.border

    BlockHeader {
        id: head
        width: parent.width
        label: root.block.language || "código"
        CopyButton {
            payload: root.code
        }
    }
    CodePane {
        id: pane
        anchors.top: head.bottom
        x: 14
        width: parent.width - 28
        height: root.folded ? Math.min(implicitHeight, root.foldHeight) : implicitHeight
        text: root.code
        language: root.block.language || ""
        fontSize: root.fontSize - 2
    }
    Text {
        id: toggle
        visible: root.foldable
        anchors.top: pane.bottom
        anchors.topMargin: 4
        x: 14
        textFormat: Text.PlainText
        text: root.folded ? "Mostrar tudo (" + root.lines + " linhas)" : "Recolher"
        color: Theme.secondary
        font.pixelSize: Theme.fontSmall
        font.underline: true
        Accessible.role: Accessible.Button
        Accessible.name: text
        TapHandler {
            onTapped: root.unfolded = !root.unfolded
        }
    }
}
