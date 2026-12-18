import QtQuick
import QtQuick.Controls
import Zabot

// Tabela com o alinhamento de cada coluna. Quando as colunas não cabem na largura, a tabela rola
// de lado em vez de espremer o texto.
Rectangle {
    id: root
    property var block: ({})
    property color textColor: Theme.text
    property int fontSize: Theme.fontTitle
    signal linkActivated(string link)

    readonly property int columns: Math.max(1, block.columns || 1)
    readonly property real narrowest: 120
    readonly property real cell: Math.max(narrowest, (width - 2) / columns)
    // Tabela longa (auditoria 3.6 item 18): mostra as primeiras linhas e cresce por "Mostrar mais",
    // em vez de criar milhares de células de uma vez dentro da lista da conversa.
    readonly property int step: 50
    readonly property int total: (block.rows || []).length
    property int limit: step
    readonly property var visibleRows: total > limit ? block.rows.slice(0, limit) : (block.rows || [])

    implicitWidth: columns * 180 + 2
    implicitHeight: pane.height + 2
    radius: Theme.radiusSmall
    color: "transparent"
    border.width: 1
    border.color: Theme.borderStrong
    clip: true

    Flickable {
        id: pane
        x: 1
        y: 1
        width: parent.width - 2
        height: grid.implicitHeight + (bar.visible ? 10 : 0)
        contentWidth: root.columns * root.cell
        contentHeight: grid.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalFlick
        ScrollBar.horizontal: ScrollBar {
            id: bar
            visible: pane.contentWidth > pane.width + 0.5
            policy: ScrollBar.AsNeeded
        }
        Column {
            id: grid
            TableRow {
                cells: root.block.header || []
                aligns: root.block.aligns || []
                heading: true
                cellWidth: root.cell
                textColor: root.textColor
                fontSize: root.fontSize - 1
                onLinkActivated: link => root.linkActivated(link)
            }
            Repeater {
                model: root.visibleRows
                TableRow {
                    required property var modelData
                    cells: modelData
                    aligns: root.block.aligns || []
                    cellWidth: root.cell
                    textColor: root.textColor
                    fontSize: root.fontSize - 1
                    onLinkActivated: link => root.linkActivated(link)
                }
            }
            // Linhas que ainda não aparecem.
            Text {
                visible: root.total > root.limit
                width: pane.width
                height: visible ? implicitHeight + 16 : 0
                verticalAlignment: Text.AlignVCenter
                leftPadding: 12
                textFormat: Text.PlainText
                text: qsTr("Mostrar mais %1 de %2 linhas restantes").arg(Math.min(root.step, root.total - root.limit)).arg(root.total - root.limit)
                color: Theme.secondary
                font.pixelSize: root.fontSize - 2
                font.underline: true
                Accessible.role: Accessible.Button
                Accessible.name: text
                Accessible.onPressAction: root.limit += root.step
                TapHandler {
                    onTapped: root.limit += root.step
                }
                HoverHandler {
                    cursorShape: Qt.PointingHandCursor
                }
            }
        }
    }
}
