import QtQuick
import Zabot

// Desenha a geometria que o núcleo calculou para um diagrama Mermaid (`Markdown.diagram`): as
// molduras dos grupos, as ligações e as caixas num Canvas, e os textos por cima. Nada aqui
// interpreta o diagrama; posições e tamanhos chegam prontos.
Item {
    id: root
    property var diagram: ({})
    property int fontSize: Theme.fontSmall

    readonly property var nodes: diagram.nodes || []
    readonly property var edges: diagram.edges || []
    readonly property var groups: diagram.groups || []
    readonly property bool sideways: diagram.horizontal === true

    implicitWidth: diagram.width || 0
    implicitHeight: diagram.height || 0

    // Direção em que a ligação chega ao ponto (x1, y1), em radianos.
    function heading(edge, x0, y0, x1, y1) {
        if (edge.curved && root.sideways && x0 !== x1)
            return x1 > x0 ? 0 : Math.PI
        if (edge.curved && !root.sideways && y0 !== y1)
            return y1 > y0 ? Math.PI / 2 : -Math.PI / 2
        return Math.atan2(y1 - y0, x1 - x0)
    }

    function polygon(ctx, points) {
        ctx.moveTo(points[0], points[1])
        for (let i = 2; i + 1 < points.length; i += 2)
            ctx.lineTo(points[i], points[i + 1])
        ctx.closePath()
    }

    // Ponta de ligação com o bico em (x, y), apontando para `angle`.
    function drawTip(ctx, kind, x, y, angle) {
        if (!kind || kind === "none")
            return
        ctx.save()
        ctx.translate(x, y)
        ctx.rotate(angle)
        ctx.lineWidth = 1.4
        ctx.beginPath()
        if (kind === "arrow") {
            root.polygon(ctx, [0, 0, -9, -4.5, -9, 4.5])
        } else if (kind === "open") {
            ctx.moveTo(-9, -5)
            ctx.lineTo(0, 0)
            ctx.lineTo(-9, 5)
        } else if (kind === "cross") {
            ctx.moveTo(-10, -5)
            ctx.lineTo(-2, 5)
            ctx.moveTo(-10, 5)
            ctx.lineTo(-2, -5)
        } else if (kind === "circle") {
            ctx.ellipse(-9, -4.5, 9, 9)
        } else if (kind === "triangle") {
            root.polygon(ctx, [0, 0, -12, -7, -12, 7])
        } else {
            root.polygon(ctx, [0, 0, -8, -5, -16, 0, -8, 5])
        }
        if (kind !== "open" && kind !== "cross") {
            // Pontas vazadas tapam a linha que passa por dentro delas.
            if (kind === "circle" || kind === "triangle" || kind === "diamond_open")
                ctx.fillStyle = String(Theme.sheet)
            ctx.fill()
        }
        ctx.stroke()
        ctx.restore()
    }

    function drawEdge(ctx, edge) {
        const p = edge.points
        const n = p.length
        if (n < 4)
            return
        const life = edge.stroke === "lifeline"
        const tone = String(life ? Theme.faint : Theme.muted)
        ctx.strokeStyle = tone
        ctx.fillStyle = tone
        ctx.lineWidth = edge.stroke === "thick" ? 2.6 : life ? 1 : 1.4
        ctx.setLineDash(edge.stroke === "dotted" ? [4, 4] : life ? [6, 5] : [])
        ctx.beginPath()
        ctx.moveTo(p[0], p[1])
        for (let i = 2; i + 1 < n; i += 2) {
            const x0 = p[i - 2]
            const y0 = p[i - 1]
            const x1 = p[i]
            const y1 = p[i + 1]
            if (!edge.curved)
                ctx.lineTo(x1, y1)
            else if (root.sideways)
                ctx.bezierCurveTo((x0 + x1) / 2, y0, (x0 + x1) / 2, y1, x1, y1)
            else
                ctx.bezierCurveTo(x0, (y0 + y1) / 2, x1, (y0 + y1) / 2, x1, y1)
        }
        ctx.stroke()
        ctx.setLineDash([])
        root.drawTip(ctx, edge.head, p[n - 2], p[n - 1],
                     root.heading(edge, p[n - 4], p[n - 3], p[n - 2], p[n - 1]))
        root.drawTip(ctx, edge.tail, p[0], p[1], root.heading(edge, p[2], p[3], p[0], p[1]))
    }

    function drawNode(ctx, node) {
        const x = node.x
        const y = node.y
        const w = node.w
        const h = node.h
        const shape = node.shape
        const dot = shape === "start" || shape === "finish"
        const bar = shape === "rounded" && node.text === ""
        ctx.lineWidth = 1.2
        ctx.setLineDash([])
        ctx.fillStyle = String(shape === "note" ? Theme.hover
                             : dot ? Theme.secondary
                             : bar ? Theme.faint
                             : Theme.raised)
        ctx.strokeStyle = String(shape === "note" ? Theme.warning
                               : shape === "actor" ? Theme.unread
                               : dot ? Theme.secondary
                               : Theme.faint)
        ctx.beginPath()
        if (shape === "start") {
            ctx.ellipse(x, y, w, h)
            ctx.fill()
            return
        }
        if (shape === "finish") {
            ctx.ellipse(x + 0.6, y + 0.6, w - 1.2, h - 1.2)
            ctx.stroke()
            ctx.beginPath()
            ctx.ellipse(x + 5, y + 5, w - 10, h - 10)
            ctx.fill()
            return
        }
        const curve = Math.min(8, h / 5)
        if (shape === "rounded") {
            const r = Math.min(10, h / 2)
            ctx.roundedRect(x, y, w, h, r, r)
        } else if (shape === "stadium" || shape === "actor") {
            ctx.roundedRect(x, y, w, h, h / 2, h / 2)
        } else if (shape === "circle") {
            ctx.ellipse(x, y, w, h)
        } else if (shape === "diamond") {
            root.polygon(ctx, [x + w / 2, y, x + w, y + h / 2, x + w / 2, y + h, x, y + h / 2])
        } else if (shape === "hexagon") {
            const c = Math.min(h / 2, w / 4)
            root.polygon(ctx, [x + c, y, x + w - c, y, x + w, y + h / 2,
                               x + w - c, y + h, x + c, y + h, x, y + h / 2])
        } else if (shape === "flag") {
            const c = Math.min(h / 2, 14)
            root.polygon(ctx, [x, y, x + w, y, x + w, y + h, x, y + h, x + c, y + h / 2])
        } else if (shape === "cylinder") {
            ctx.moveTo(x, y + curve)
            ctx.bezierCurveTo(x, y - curve / 3, x + w, y - curve / 3, x + w, y + curve)
            ctx.lineTo(x + w, y + h - curve)
            ctx.bezierCurveTo(x + w, y + h + curve / 3, x, y + h + curve / 3, x, y + h - curve)
            ctx.closePath()
        } else {
            ctx.roundedRect(x, y, w, h, 4, 4)
        }
        ctx.fill()
        ctx.stroke()
        // Traços de dentro da forma.
        ctx.beginPath()
        if (shape === "subroutine") {
            ctx.moveTo(x + 8, y)
            ctx.lineTo(x + 8, y + h)
            ctx.moveTo(x + w - 8, y)
            ctx.lineTo(x + w - 8, y + h)
        } else if (shape === "class" && node.header > 0 && node.header < h) {
            ctx.moveTo(x, y + node.header)
            ctx.lineTo(x + w, y + node.header)
        } else if (shape === "cylinder") {
            ctx.moveTo(x, y + curve)
            ctx.bezierCurveTo(x, y + curve * 7 / 3, x + w, y + curve * 7 / 3, x + w, y + curve)
        } else {
            return
        }
        ctx.stroke()
    }

    Repeater {
        model: root.groups
        Rectangle {
            id: frame
            required property var modelData
            x: modelData.x
            y: modelData.y
            width: modelData.w
            height: modelData.h
            radius: Theme.radiusSmall
            color: "transparent"
            border.width: 1
            border.color: Theme.borderStrong
            Text {
                x: 8
                y: 4
                width: parent.width - 16
                text: frame.modelData.title
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: Theme.muted
                font.pixelSize: root.fontSize
            }
        }
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.lineJoin = "round"
            ctx.lineCap = "round"
            const edges = root.edges
            for (let i = 0; i < edges.length; ++i)
                root.drawEdge(ctx, edges[i])
            const nodes = root.nodes
            for (let k = 0; k < nodes.length; ++k)
                root.drawNode(ctx, nodes[k])
        }
        Connections {
            target: root
            function onDiagramChanged() {
                canvas.requestPaint()
            }
        }
    }

    Repeater {
        model: root.nodes
        Item {
            id: box
            required property var modelData
            readonly property bool classBox: modelData.shape === "class"
            x: modelData.x
            y: modelData.y
            width: modelData.w
            height: modelData.h
            Text {
                width: parent.width
                height: box.classBox ? box.modelData.header : parent.height
                topPadding: box.modelData.shape === "cylinder" ? 8 : 0
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: box.modelData.text
                textFormat: Text.PlainText
                color: Theme.text
                font.pixelSize: root.fontSize
                font.weight: box.classBox ? Font.DemiBold : Font.Normal
            }
            Column {
                x: 12
                y: box.modelData.header + 6
                Repeater {
                    model: box.classBox ? box.modelData.members : []
                    Text {
                        required property string modelData
                        text: modelData
                        textFormat: Text.PlainText
                        color: Theme.secondary
                        font.pixelSize: root.fontSize
                    }
                }
            }
        }
    }

    Repeater {
        model: root.edges
        Rectangle {
            id: tag
            required property var modelData
            visible: modelData.label !== ""
            x: modelData.lx - width / 2
            y: modelData.ly - height / 2
            width: modelData.lw + 8
            height: modelData.lh + 2
            radius: 4
            color: Theme.sheet
            Text {
                anchors.centerIn: parent
                horizontalAlignment: Text.AlignHCenter
                text: tag.modelData.label
                textFormat: Text.PlainText
                color: Theme.secondary
                font.pixelSize: root.fontSize
            }
        }
    }
}
