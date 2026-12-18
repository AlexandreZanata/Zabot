import QtQuick
import Zabot

// Texto em Markdown, um componente por bloco. `blocks` é a lista (ou o modelo) que o núcleo
// entrega; `natural` é a largura que o conteúdo pede sem quebrar linha, para a bolha se ajustar.
Column {
    id: root
    property var blocks: []
    property color textColor: Theme.text
    property int fontSize: Theme.fontTitle
    property real natural: 0
    // Pasta de onde as imagens podem vir (a de trabalho do bot); vazio: nenhuma imagem de arquivo.
    property string baseDir
    signal linkActivated(string link)

    spacing: 10

    function measure() {
        let widest = 0
        for (let i = 0; i < items.count; ++i) {
            const item = items.itemAt(i)
            if (item)
                widest = Math.max(widest, item.implicitWidth)
        }
        natural = Math.ceil(widest)
    }

    Repeater {
        id: items
        model: root.blocks
        onItemAdded: root.measure()
        onItemRemoved: root.measure()
        MarkdownBlock {
            required property var modelData
            width: root.width
            block: modelData
            textColor: root.textColor
            fontSize: root.fontSize
            baseDir: root.baseDir
            onImplicitWidthChanged: root.measure()
            onLinkActivated: link => root.linkActivated(link)
        }
    }
}
