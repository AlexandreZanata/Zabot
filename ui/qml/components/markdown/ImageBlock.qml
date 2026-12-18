import QtQuick
import Zabot

// Imagem de uma mensagem. Só aparece a que o núcleo libera (`Markdown.imageUrl`): `data:` ou
// arquivo dentro da pasta de trabalho. Endereço da web nunca é buscado: vira link para o dono
// abrir; o resto fica só com o texto alternativo.
Item {
    id: root
    property var block: ({})
    property string baseDir
    property color textColor: Theme.text
    property int fontSize: Theme.fontTitle
    signal linkActivated(string link)

    readonly property string source: block.source || ""
    readonly property url shown: Markdown.imageUrl(source, baseDir)
    readonly property bool local: shown.toString() !== "" && picture.status !== Image.Error
    readonly property bool web: Markdown.isWebLink(source)
    readonly property real widest: 560

    implicitWidth: local ? Math.min(picture.implicitWidth, widest) : caption.implicitWidth
    implicitHeight: local ? picture.height + legend.height : caption.implicitHeight

    Image {
        id: picture
        visible: root.local
        source: root.shown
        asynchronous: true
        fillMode: Image.PreserveAspectFit
        width: Math.min(implicitWidth, root.width, root.widest)
        height: implicitWidth > 0 ? width * implicitHeight / implicitWidth : 0
    }
    Text {
        id: legend
        visible: root.local && text !== ""
        y: picture.height
        width: parent.width
        height: visible ? implicitHeight + 6 : 0
        verticalAlignment: Text.AlignBottom
        text: root.block.title || ""
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: Theme.muted
        font.pixelSize: Theme.fontSmall
    }
    Text {
        id: caption
        visible: !root.local
        width: parent.width
        text: root.web ? (root.block.html || "") : "[" + (root.block.alt || "imagem") + "]"
        textFormat: root.web ? Text.RichText : Text.PlainText
        wrapMode: Text.Wrap
        color: root.web ? root.textColor : Theme.muted
        linkColor: Theme.unread
        font.pixelSize: root.fontSize
        onLinkActivated: link => root.linkActivated(link)
        HoverHandler {
            cursorShape: caption.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor
        }
    }
}
