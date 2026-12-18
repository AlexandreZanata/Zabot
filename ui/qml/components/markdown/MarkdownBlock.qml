import QtQuick
import Zabot

// Um bloco de Markdown, já convertido pelo núcleo (`markdown_blocks`). Aqui só se escolhe o
// componente de cada tipo; `implicitWidth` é a largura natural, sem quebra de linha.
Loader {
    id: root
    property var block: ({})
    property color textColor: Theme.text
    property int fontSize: Theme.fontTitle
    // Pasta de onde as imagens da mensagem podem vir (a de trabalho do bot); vazio: nenhuma.
    property string baseDir
    signal linkActivated(string link)

    readonly property string kind: block.type || "text"
    readonly property var kinds: ({
        code: code, mermaid: mermaid, math: math, table: table, rule: rule, quote: quote,
        image: image, details: details, footnotes: footnotes
    })
    sourceComponent: kinds[kind] || prose

    Component {
        id: prose
        ProseBlock {
            block: root.block
            textColor: root.textColor
            fontSize: root.fontSize
            onLinkActivated: link => root.linkActivated(link)
        }
    }
    Component {
        id: quote
        QuoteBlock {
            block: root.block
            textColor: root.textColor
            fontSize: root.fontSize
            onLinkActivated: link => root.linkActivated(link)
        }
    }
    Component {
        id: code
        CodeBlock {
            block: root.block
            fontSize: root.fontSize
        }
    }
    Component {
        id: mermaid
        MermaidBlock {
            block: root.block
            fontSize: root.fontSize
        }
    }
    Component {
        id: math
        MathBlock {
            block: root.block
            textColor: root.textColor
            fontSize: root.fontSize
        }
    }
    Component {
        id: table
        TableBlock {
            block: root.block
            textColor: root.textColor
            fontSize: root.fontSize
            onLinkActivated: link => root.linkActivated(link)
        }
    }
    Component {
        id: image
        ImageBlock {
            block: root.block
            baseDir: root.baseDir
            textColor: root.textColor
            fontSize: root.fontSize
            onLinkActivated: link => root.linkActivated(link)
        }
    }
    Component {
        id: details
        DetailsBlock {
            block: root.block
            baseDir: root.baseDir
            textColor: root.textColor
            fontSize: root.fontSize
            onLinkActivated: link => root.linkActivated(link)
        }
    }
    Component {
        id: footnotes
        Column {
            spacing: 8
            Rectangle {
                width: Math.min(parent.width, 160)
                height: 1
                color: Theme.borderStrong
            }
            ProseBlock {
                width: parent.width
                block: root.block
                textColor: Theme.secondary
                fontSize: root.fontSize - 2
                onLinkActivated: link => root.linkActivated(link)
            }
        }
    }
    Component {
        id: rule
        Item {
            implicitWidth: 120
            implicitHeight: 9
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width
                height: 1
                color: Theme.borderStrong
            }
        }
    }
}
