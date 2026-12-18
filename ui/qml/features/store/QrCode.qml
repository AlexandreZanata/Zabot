import QtQuick
import Zabot

// Código QR desenhado a partir dos módulos (`["0101…", …]`, 1 = escuro), sempre preto no branco
// para a câmera do celular ler, com a margem de 4 módulos que o padrão pede.
Rectangle {
    id: root
    property var matrix: []
    property int size: 232
    readonly property int modules: matrix.length > 0 ? matrix.length + 8 : 1

    implicitWidth: size
    implicitHeight: size
    radius: Theme.radius
    color: Theme.qrPaper

    onMatrixChanged: canvas.requestPaint()

    Canvas {
        id: canvas
        anchors.fill: parent
        anchors.margins: 6
        renderStrategy: Canvas.Cooperative
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.fillStyle = Theme.qrPaper
            ctx.fillRect(0, 0, width, height)
            const rows = root.matrix
            if (rows.length === 0)
                return
            const cell = Math.floor(Math.min(width, height) / root.modules)
            const offset = Math.floor((Math.min(width, height) - cell * rows.length) / 2)
            ctx.fillStyle = Theme.qrInk
            for (let y = 0; y < rows.length; ++y) {
                const row = rows[y]
                for (let x = 0; x < row.length; ++x) {
                    if (row.charAt(x) === "1")
                        ctx.fillRect(offset + x * cell, offset + y * cell, cell, cell)
                }
            }
        }
    }
}
