import QtQuick
import Zabot

// `<details><summary>`: título clicável que mostra ou recolhe o conteúdo. O conteúdo é outra
// lista de blocos; ela é carregada pelo endereço do arquivo porque um componente QML não pode
// conter a si mesmo.
Item {
    id: root
    property var block: ({})
    property string baseDir
    property color textColor: Theme.text
    property int fontSize: Theme.fontTitle
    signal linkActivated(string link)

    property bool expanded: block.open === true

    implicitWidth: Math.max(summary.implicitWidth + 28, inner.item ? inner.item.natural + 22 : 0)
    implicitHeight: head.height + (expanded ? inner.height + 8 : 0)

    Item {
        id: head
        width: parent.width
        height: Math.max(26, summary.implicitHeight + 6)
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            name: root.expanded ? "chevron-down" : "chevron-right"
            size: 16
            color: Theme.muted
        }
        Text {
            id: summary
            x: 22
            width: parent.width - 22
            anchors.verticalCenter: parent.verticalCenter
            text: root.block.summary || "Detalhes"
            textFormat: Text.RichText
            wrapMode: Text.Wrap
            color: root.textColor
            linkColor: Theme.unread
            font.pixelSize: root.fontSize
            font.weight: Font.DemiBold
            onLinkActivated: link => root.linkActivated(link)
        }
        TapHandler {
            onTapped: root.expanded = !root.expanded
        }
        HoverHandler {
            cursorShape: Qt.PointingHandCursor
        }
    }
    Rectangle {
        visible: root.expanded
        x: 7
        y: head.height + 2
        width: 2
        height: inner.height + 4
        radius: 1
        color: Theme.borderStrong
    }
    Loader {
        id: inner
        active: root.expanded
        x: 22
        y: head.height + 4
        width: parent.width - 22
        source: "MarkdownView.qml"
    }
    Binding {
        target: inner.item
        property: "blocks"
        value: root.block.blocks || []
        when: inner.status === Loader.Ready
    }
    Binding {
        target: inner.item
        property: "baseDir"
        value: root.baseDir
        when: inner.status === Loader.Ready
    }
    Binding {
        target: inner.item
        property: "textColor"
        value: root.textColor
        when: inner.status === Loader.Ready
    }
    Binding {
        target: inner.item
        property: "fontSize"
        value: root.fontSize
        when: inner.status === Loader.Ready
    }
    Connections {
        target: inner.item
        ignoreUnknownSignals: true
        function onLinkActivated(link) {
            root.linkActivated(link)
        }
    }
}
