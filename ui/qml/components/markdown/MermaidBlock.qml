import QtQuick
import QtQuick.Controls
import Zabot

// Bloco ```mermaid: o diagrama desenhado pelo próprio app, com a opção de ver e copiar o código.
// Enquanto o bloco ainda chega (`open`), e quando o diagrama não pode ser desenhado, fica o
// código, com um aviso discreto no segundo caso. Diagrama mais largo que a mensagem rola de lado.
Rectangle {
    id: root
    property var block: ({})
    property int fontSize: Theme.fontTitle

    readonly property string source: block.text || ""
    readonly property bool pending: block.open === true
    readonly property var diagram: pending ? ({}) : Markdown.diagram(source, Theme.fontSmall)
    readonly property bool drawable: diagram.ok === true
    property bool showCode: false
    readonly property bool drawing: drawable && !showCode

    implicitWidth: Math.max((drawing ? picture.width : pane.natural) + 28, 220)
    implicitHeight: head.height + (drawing ? view.height : pane.height) + 12
    radius: Theme.radius
    color: Theme.sheet
    border.width: 1
    border.color: Theme.border

    BlockHeader {
        id: head
        width: parent.width
        label: qsTr("mermaid")
        notice: root.pending || root.drawable ? ""
              : "Não deu para desenhar: " + (root.diagram.error || "erro no diagrama")
        IconButton {
            visible: root.drawable
            implicitWidth: 28
            implicitHeight: 28
            iconSize: 15
            iconName: root.showCode ? "layers" : "terminal"
            tip: root.showCode ? "Ver o diagrama" : "Ver o código"
            onClicked: root.showCode = !root.showCode
        }
        CopyButton {
            payload: root.source
        }
    }
    CodePane {
        id: pane
        visible: !root.drawing
        anchors.top: head.bottom
        x: 14
        width: parent.width - 28
        height: implicitHeight
        text: root.source
        fontSize: root.fontSize - 2
    }
    Flickable {
        id: view
        visible: root.drawing
        anchors.top: head.bottom
        x: 14
        width: parent.width - 28
        height: picture.height + (bar.visible ? 10 : 0)
        contentWidth: picture.width
        contentHeight: picture.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.HorizontalFlick
        ScrollBar.horizontal: ScrollBar {
            id: bar
            visible: view.contentWidth > view.width
            policy: ScrollBar.AsNeeded
        }
        Loader {
            id: picture
            active: root.drawable
            x: Math.max(0, (view.width - width) / 2)
            sourceComponent: root.diagram.kind === "pie" ? pie : graph
        }
    }

    Component {
        id: graph
        MermaidCanvas {
            diagram: root.diagram
            fontSize: Theme.fontSmall
        }
    }
    Component {
        id: pie
        MermaidPie {
            diagram: root.diagram
            fontSize: Theme.fontSmall
        }
    }
}
