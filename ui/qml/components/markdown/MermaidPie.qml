import QtQuick
import Zabot

// Gráfico de pizza de um bloco Mermaid `pie`: o núcleo entrega as fatias como frações da volta;
// aqui ficam o raio, as cores do tema e a legenda com a porcentagem.
Item {
    id: root
    property var diagram: ({})
    property int fontSize: Theme.fontSmall

    readonly property var slices: diagram.slices || []
    readonly property var tones: [Theme.accent, Theme.success, Theme.warning, Theme.spark,
                                  Theme.unread, Theme.danger, Theme.badgeText, Theme.secondary,
                                  Theme.muted]
    readonly property int side: 180

    implicitWidth: Math.max(side + 24 + legend.implicitWidth, heading.implicitWidth)
    implicitHeight: heading.height + Math.max(side, legend.implicitHeight)

    function percent(sweep) {
        return String(Math.round(sweep * 1000) / 10).replace(".", ",") + "%"
    }

    Text {
        id: heading
        visible: text !== ""
        height: visible ? implicitHeight + 10 : 0
        text: root.diagram.title || ""
        textFormat: Text.PlainText
        color: Theme.text
        font.pixelSize: root.fontSize + 1
        font.weight: Font.DemiBold
    }

    Canvas {
        id: disc
        y: heading.height
        width: root.side
        height: root.side
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const center = root.side / 2
            const slices = root.slices
            ctx.lineWidth = 1.5
            ctx.strokeStyle = String(Theme.sheet)
            for (let i = 0; i < slices.length; ++i) {
                const from = (slices[i].start - 0.25) * 2 * Math.PI
                const to = from + slices[i].sweep * 2 * Math.PI
                ctx.fillStyle = String(root.tones[i % root.tones.length])
                ctx.beginPath()
                ctx.moveTo(center, center)
                ctx.arc(center, center, center - 2, from, to, false)
                ctx.closePath()
                ctx.fill()
                ctx.stroke()
            }
        }
        Connections {
            target: root
            function onDiagramChanged() {
                disc.requestPaint()
            }
        }
    }

    Column {
        id: legend
        x: root.side + 24
        y: heading.height + Math.max(0, (root.side - implicitHeight) / 2)
        spacing: 6
        Repeater {
            model: root.slices
            Row {
                id: entry
                required property var modelData
                required property int index
                spacing: 8
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 10
                    height: 10
                    radius: 2
                    color: root.tones[entry.index % root.tones.length]
                }
                Text {
                    text: entry.modelData.label + "  " + root.percent(entry.modelData.sweep)
                    textFormat: Text.PlainText
                    color: Theme.secondary
                    font.pixelSize: root.fontSize
                }
            }
        }
    }
}
