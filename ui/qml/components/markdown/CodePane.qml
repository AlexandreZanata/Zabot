import QtQuick
import QtQuick.Controls
import Zabot

// Texto de código: linha longa rola de lado em vez de quebrar (código quebrado engana a leitura).
// O realce de sintaxe vem do núcleo; aqui só se escolhem as cores do tema.
Flickable {
    id: root
    property string text
    property string language
    property int fontSize: Theme.fontBody
    readonly property real natural: source.implicitWidth
    readonly property var colors: ({
        comment: Theme.muted, string: Theme.success, number: Theme.warning, keyword: Theme.unread,
        inserted: Theme.success, deleted: Theme.danger, meta: Theme.muted
    })
    // O texto que já está no TextEdit.
    property string applied: ""

    // Bloco de uma resposta que ainda chega (DEC-84): quando o texto novo só acrescenta ao que
    // está na tela, o resto entra no fim e o layout e o realce refazem só as linhas novas. Trocar
    // o texto inteiro a cada pedaço refazia o bloco todo, com custo que cresce com o tamanho.
    function sync() {
        const next = root.text
        if (next === applied)
            return
        if (applied.length > 0 && next.length > applied.length && next.startsWith(applied)) {
            const before = source.length
            const added = next.substring(applied.length)
            source.insert(before, added)
            if (source.length === before + added.length) {
                applied = next
                return
            }
        }
        // Mudou no meio (ou o fim de linha foi normalizado): troca tudo, como antes.
        source.text = next
        applied = next
    }

    implicitWidth: source.implicitWidth
    implicitHeight: source.implicitHeight + (bar.visible ? 10 : 0)
    contentWidth: source.implicitWidth
    contentHeight: source.implicitHeight
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    flickableDirection: Flickable.HorizontalFlick

    onTextChanged: sync()
    onLanguageChanged: Markdown.highlight(source.textDocument, root.language, root.colors)
    Component.onCompleted: {
        sync()
        Markdown.highlight(source.textDocument, root.language, root.colors)
    }

    ScrollBar.horizontal: ScrollBar {
        id: bar
        visible: root.contentWidth > root.width
        policy: ScrollBar.AsNeeded
    }
    TextEdit {
        id: source
        textFormat: TextEdit.PlainText
        wrapMode: TextEdit.NoWrap
        readOnly: true
        selectByMouse: true
        color: Theme.secondary
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentText
        font.family: Theme.mono
        font.pixelSize: root.fontSize
    }
}
