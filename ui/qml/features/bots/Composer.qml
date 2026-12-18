import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import Zabot

// Campo de mensagem: Enter envia, Shift+Enter quebra a linha. Durante a resposta, Enter põe a
// mensagem na fila (DEC-88) e o botão, com o campo vazio, para o agente. O texto é avisado a cada
// mudança (`edited`) para o rascunho sobreviver ao app fechar. `@` abre a lista de agentes e apps para mencionar (DEC-82): setas escolhem, Enter ou Tab
// inserem, Esc fecha. O texto leva `@<nome>` (legível para o agente) e a menção escolhida aparece
// como badge acima do campo; o envio leva a lista estruturada junto. O `+` anexa imagens e arquivos
// (DEC-98), que também chegam arrastados ou colados (Ctrl+V): imagens viram miniaturas e os demais,
// um cartão com nome e tamanho; o X tira o anexo antes de enviar.
Rectangle {
    id: root
    property string placeholder: "Mensagem"
    property bool busy: false
    /// Quem pode ser mencionado: `[{kind, id, name, description, icon, color}]` (`kind` é `bot` ou
    /// `app`), vindo dos dados (bots e catálogo de conectores).
    property var candidates: []
    /// Menções escolhidas: `[{kind, id, name}]`.
    property var mentions: []
    /// Anexos escolhidos: `[{path, name, size, image, url}]` (ver `Chat.fileInfo`).
    property var attachments: []
    /// O texto no campo.
    property alias text: input.text
    /// As sugestões de menção estão abertas (o Esc fecha elas, não para o agente).
    readonly property bool suggesting: popup.opened
    /// Controles extras ao lado do botão de enviar (o anel de contexto, DEC-174).
    property alias trailing: trailingSlot.data
    /// A mensagem a que o dono está respondendo: `{author, text}`; nulo sem resposta.
    property var reply: null
    readonly property bool replying: reply !== null
    signal send(string text, var mentions, var files)
    signal stop
    /// O texto ou as menções mudaram (rascunho).
    signal edited(string text, var mentions)
    /// ↑ com o campo vazio: volta ao cartão de pedidos (DEC-264).
    signal upFromEmpty
    /// O campo ganhou o foco: o agente do bot pode ir subindo (DEC-261).
    signal focused

    /// Onde está o `@` da menção em andamento (-1: nenhuma) e o que veio depois dele.
    property int mentionStart: -1
    property string mentionQuery: ""
    /// Trocando o texto por conta própria: as mudanças não reabrem a lista.
    property bool editing: false

    function focusInput() {
        input.forceActiveFocus()
    }
    /// Deixa um texto pronto no campo, sem enviar: o dono revisa e manda.
    function draft(text) {
        mentions = []
        input.text = text
        input.cursorPosition = input.length
        input.forceActiveFocus()
    }
    /// Volta um rascunho (`{text, mentions}`) para o campo, sem avisar `edited`.
    function restore(saved) {
        editing = true
        input.text = saved && saved.text ? saved.text : ""
        input.cursorPosition = input.length
        mentions = saved && saved.mentions ? saved.mentions : []
        editing = false
        closeMentions()
    }
    /// Junta um arquivo (`Chat.fileInfo`) aos anexos, sem repetir; falso se não serve.
    function addFile(info) {
        if (!info || !info.path)
            return false
        if (attachments.some(a => a.path === info.path))
            return true
        if (attachments.length >= 20)
            return false
        attachments = attachments.concat([info])
        return true
    }
    function addUrls(urls) {
        for (const url of urls)
            addFile(Chat.fileInfo(url))
        input.forceActiveFocus()
    }
    function removeAttachment(index) {
        attachments = attachments.filter((_, i) => i !== index)
        input.forceActiveFocus()
    }
    /// Começa uma resposta à mensagem de `author`: a citação aparece acima do campo.
    function startReply(author, text) {
        reply = { author: author, text: text }
        input.forceActiveFocus()
    }
    function cancelReply() {
        reply = null
        input.forceActiveFocus()
    }
    /// A citação como o agente a recebe e a conversa a mostra: `> **Autor**`, as linhas citadas
    /// (até ~600 caracteres) e uma linha em branco antes da mensagem.
    function quoted(r) {
        let body = r.text.trim()
        if (body.length > 600) {
            body = body.substring(0, 600)
            const cut = body.lastIndexOf("\n")
            if (cut > 300)
                body = body.substring(0, cut)
            body += " …"
        }
        const lines = body.split("\n").map(line => "> " + line)
        return "> **" + r.author.replace(/[*\n]/g, "") + "**\n" + lines.join("\n") + "\n\n"
    }
    function submit() {
        const text = input.text.trim()
        if (text === "" && attachments.length === 0)
            return
        // Só valem as menções cujo `@<nome>` ainda está no texto.
        const kept = mentions.filter(m => text.indexOf("@" + m.name) >= 0)
        const message = text === "" ? "Veja os anexos." : text
        send(reply ? quoted(reply) + message : message, kept, attachments)
        reply = null
        editing = true
        input.clear()
        editing = false
        mentions = []
        attachments = []
        closeMentions()
        edited("", [])
    }

    function closeMentions() {
        mentionStart = -1
        mentionQuery = ""
        popup.close()
    }
    /// Confere se o cursor está logo depois de `@<algo sem espaço>` e filtra a lista.
    function updateMention() {
        if (editing)
            return
        const before = input.text.substring(0, input.cursorPosition)
        const at = before.lastIndexOf("@")
        if (at < 0 || (at > 0 && !/\s/.test(before.charAt(at - 1)))) {
            closeMentions()
            return
        }
        const query = before.substring(at + 1)
        if (/\s/.test(query) || query.length > 40) {
            closeMentions()
            return
        }
        mentionStart = at
        mentionQuery = query
        refill()
    }
    function refill() {
        suggestions.clear()
        const q = mentionQuery.toLowerCase()
        const groups = [["bot", "Agentes"], ["app", "Apps"]]
        for (const [kind, label] of groups) {
            let shown = 0
            for (const item of candidates) {
                if (item.kind !== kind)
                    continue
                const name = (item.name || "").toLowerCase()
                if (q !== "" && name.indexOf(q) < 0 && (item.id || "").toLowerCase().indexOf(q) < 0)
                    continue
                suggestions.append({
                    kind: item.kind,
                    mentionId: item.id,
                    name: item.name || item.id,
                    description: item.description || "",
                    icon: item.icon || "",
                    tint: item.color || "",
                    group: label
                })
                if (++shown >= 8)
                    break
            }
        }
        list.currentIndex = 0
        if (suggestions.count > 0)
            popup.open()
        else
            popup.close()
    }
    function choose(index) {
        const start = mentionStart
        if (index < 0 || index >= suggestions.count || start < 0)
            return
        const item = suggestions.get(index)
        const token = "@" + item.name + " "
        const end = input.cursorPosition
        editing = true
        input.remove(start, end)
        input.insert(start, token)
        input.cursorPosition = start + token.length
        editing = false
        if (!mentions.some(m => m.kind === item.kind && m.id === item.mentionId))
            mentions = mentions.concat([{ kind: item.kind, id: item.mentionId, name: item.name }])
        edited(input.text, mentions)
        closeMentions()
        input.forceActiveFocus()
    }
    /// Tira a menção e o `@<nome>` dela do texto.
    function unmention(index) {
        const mention = mentions[index]
        const token = "@" + mention.name
        const at = input.text.indexOf(token)
        if (at >= 0) {
            const spaced = input.text.charAt(at + token.length) === " " ? 1 : 0
            editing = true
            input.remove(at, at + token.length + spaced)
            editing = false
        }
        mentions = mentions.filter((_, i) => i !== index)
        input.forceActiveFocus()
    }

    radius: Math.min(26, height / 2)
    color: Theme.surface
    border.width: 1
    border.color: input.activeFocus ? Theme.borderStrong : Theme.border
    implicitHeight: Math.min(220, Math.max(56, input.implicitHeight + 16))
                    + (chips.visible ? chips.implicitHeight + 10 : 0)
                    + (files.visible ? files.implicitHeight + 12 : 0)
                    + (replyBox.visible ? replyBox.implicitHeight + 10 : 0)

    FileDialog {
        id: picker
        title: qsTr("Anexar arquivos")
        fileMode: FileDialog.OpenFiles
        onAccepted: root.addUrls(selectedFiles)
    }

    // Arquivos arrastados para o campo viram anexos.
    DropArea {
        id: drop
        anchors.fill: parent
        keys: ["text/uri-list"]
        onDropped: drop => {
            if (drop.hasUrls) {
                root.addUrls(drop.urls)
                drop.accept()
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        visible: drop.containsDrag
        radius: root.radius
        color: "transparent"
        border.width: 2
        border.color: Theme.accent
    }

    ListModel {
        id: suggestions
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        anchors.topMargin: chips.visible || files.visible || replyBox.visible ? 10 : 0
        spacing: 0

        // Respondendo a uma mensagem: quem disse, o trecho e o x para desistir.
        Rectangle {
            id: replyBox
            visible: root.replying
            Layout.fillWidth: true
            Layout.leftMargin: 4
            Layout.rightMargin: 4
            Layout.bottomMargin: 4
            implicitHeight: Math.min(replyColumn.implicitHeight + 16, 130)
            radius: 14
            color: Theme.hover
            clip: true
            ColumnLayout {
                id: replyColumn
                anchors.left: parent.left
                anchors.right: closeReply.left
                anchors.top: parent.top
                anchors.margins: 8
                anchors.leftMargin: 14
                spacing: 2
                Text {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: root.reply ? qsTr("Respondendo a %1").arg(root.reply.author) : ""
                    color: Theme.muted
                    font.pixelSize: Theme.fontSmall
                    font.weight: Font.DemiBold
                }
                MarkdownView {
                    Layout.fillWidth: true
                    blocks: root.reply ? Markdown.blocks(root.reply.text) : []
                    textColor: Theme.secondary
                    fontSize: Theme.fontBody
                    baseDir: Bots.workdirPath(Chat.botId)
                }
            }
            IconButton {
                id: closeReply
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.rightMargin: 6
                implicitWidth: 28
                implicitHeight: 28
                iconSize: 14
                iconName: "close"
                tip: qsTr("Não responder (Esc)")
                onClicked: root.cancelReply()
            }
        }

        // Anexos: miniatura para imagem, cartão com nome e tamanho para o resto.
        Flow {
            id: files
            Layout.fillWidth: true
            Layout.leftMargin: 4
            Layout.rightMargin: 12
            Layout.bottomMargin: 2
            visible: root.attachments.length > 0
            spacing: 8
            Repeater {
                model: root.attachments
                Item {
                    id: attachment
                    required property var modelData
                    required property int index
                    width: modelData.image ? 56 : Math.min(240, card.implicitWidth)
                    height: 56
                    ToolTip.visible: hover.hovered
                    ToolTip.delay: 500
                    ToolTip.text: modelData.name + " · " + modelData.size
                    HoverHandler {
                        id: hover
                    }

                    Rectangle {
                        anchors.fill: parent
                        visible: attachment.modelData.image
                        radius: Theme.radius
                        color: Theme.hover
                        clip: true
                        Image {
                            anchors.fill: parent
                            source: attachment.modelData.image ? attachment.modelData.url : ""
                            sourceSize: Qt.size(Math.ceil(56 * Math.max(1, Screen.devicePixelRatio)), Math.ceil(56 * Math.max(1, Screen.devicePixelRatio)))
                            fillMode: Image.PreserveAspectCrop
                            asynchronous: true
                        }
                    }
                    Rectangle {
                        id: card
                        anchors.fill: parent
                        visible: !attachment.modelData.image
                        implicitWidth: cardRow.implicitWidth + 20
                        radius: Theme.radius
                        color: Theme.raised
                        border.width: 1
                        border.color: Theme.border
                        RowLayout {
                            id: cardRow
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 10
                            Rectangle {
                                Layout.preferredWidth: 34
                                Layout.preferredHeight: 34
                                radius: 8
                                color: Theme.hover
                                Icon {
                                    anchors.centerIn: parent
                                    name: "file"
                                    size: 18
                                    color: Theme.muted
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.maximumWidth: 160
                                spacing: 1
                                Text {
                                    Layout.fillWidth: true
                                    text: attachment.modelData.name
                                    textFormat: Text.PlainText
                                    color: Theme.text
                                    font.pixelSize: Theme.fontBody
                                    font.weight: Font.Medium
                                    elide: Text.ElideMiddle
                                }
                                Text {
                                    text: attachment.modelData.size
                                    textFormat: Text.PlainText
                                    color: Theme.muted
                                    font.pixelSize: Theme.fontSmall
                                }
                            }
                        }
                    }
                    AbstractButton {
                        id: removeFile
                        x: parent.width - width + 6
                        y: -6
                        width: 20
                        height: 20
                        hoverEnabled: true
                        Accessible.name: "Remover " + attachment.modelData.name
                        onClicked: root.removeAttachment(attachment.index)
                        background: Rectangle {
                            radius: 10
                            color: removeFile.hovered ? Theme.text : Theme.muted
                            border.width: 2
                            border.color: Theme.surface
                        }
                        contentItem: Item {
                            Icon {
                                anchors.centerIn: parent
                                name: "close"
                                size: 10
                                color: Theme.surface
                            }
                        }
                    }
                }
            }
        }

        Flow {
            id: chips
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            visible: root.mentions.length > 0
            spacing: 6
            Repeater {
                model: root.mentions
                MentionChip {
                    required property var modelData
                    required property int index
                    kind: modelData.kind
                    mentionId: modelData.id
                    name: modelData.name
                    removable: true
                    onRemoved: root.unmention(index)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 6

            // `+`: o menu de anexos.
            AbstractButton {
                id: plus
                Layout.alignment: Qt.AlignBottom
                Layout.bottomMargin: 9
                implicitWidth: 36
                implicitHeight: 36
                hoverEnabled: true
                Accessible.name: qsTr("Adicionar")
                ToolTip.visible: hovered && !menu.opened
                ToolTip.delay: 600
                ToolTip.text: qsTr("Anexar imagens e arquivos")
                onClicked: menu.opened ? menu.close() : menu.popup(plus, 0, -menu.implicitHeight - 6)
                background: Rectangle {
                    radius: 18
                    color: plus.down || menu.opened ? Theme.hover : plus.hovered ? Theme.hover : "transparent"
                }
                contentItem: Item {
                    Icon {
                        anchors.centerIn: parent
                        name: "plus"
                        size: 20
                        color: Theme.muted
                    }
                }
                AppMenu {
                    id: menu
                    AppMenuItem {
                        text: qsTr("Anexar arquivos")
                        iconName: "upload"
                        hint: qsTr("Imagens, PDFs, código…")
                        onTriggered: picker.open()
                    }
                }
            }

            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.topMargin: 8
                Layout.bottomMargin: 8
                clip: true
                TextArea {
                    id: input
                    placeholderText: root.replying ? qsTr("Responder...") : root.placeholder
                    placeholderTextColor: Theme.muted
                    color: Theme.text
                    selectionColor: Theme.accent
                    selectedTextColor: Theme.accentText
                    font.pixelSize: Theme.fontHeading
                    wrapMode: TextEdit.Wrap
                    verticalAlignment: TextEdit.AlignVCenter
                    background: null
                    leftPadding: 0
                    rightPadding: 0
                    onTextChanged: {
                        root.updateMention()
                        if (!root.editing)
                            root.edited(text, root.mentions)
                    }
                    onCursorPositionChanged: root.updateMention()
                    onActiveFocusChanged: {
                        if (activeFocus)
                            root.focused()
                    }
                    Keys.onPressed: event => {
                        if (popup.opened) {
                            if (event.key === Qt.Key_Down) {
                                list.currentIndex = Math.min(list.currentIndex + 1, suggestions.count - 1)
                                event.accepted = true
                                return
                            }
                            if (event.key === Qt.Key_Up) {
                                list.currentIndex = Math.max(list.currentIndex - 1, 0)
                                event.accepted = true
                                return
                            }
                            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Tab) {
                                root.choose(list.currentIndex)
                                event.accepted = true
                                return
                            }
                            if (event.key === Qt.Key_Escape) {
                                root.closeMentions()
                                event.accepted = true
                                return
                            }
                        }
                        if (event.key === Qt.Key_Escape && root.replying) {
                            root.cancelReply()
                            event.accepted = true
                            return
                        }
                        if (event.key === Qt.Key_Up && event.modifiers === Qt.NoModifier && input.text === ""
                                && root.attachments.length === 0) {
                            root.upFromEmpty()
                            event.accepted = true
                            return
                        }
                        // Ctrl+V com imagem (ou arquivo copiado) na área de transferência: anexa.
                        if (event.matches(StandardKey.Paste)) {
                            if (root.addFile(Chat.pasteImage()))
                                event.accepted = true
                            return
                        }
                        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !(event.modifiers & Qt.ShiftModifier)) {
                            event.accepted = true
                            root.submit()
                        }
                    }
                }
            }

            RowLayout {
                id: trailingSlot
                Layout.alignment: Qt.AlignBottom
                Layout.bottomMargin: 9
                spacing: 4
            }

            AbstractButton {
                id: action
                readonly property bool typed: input.text.trim() !== "" || root.attachments.length > 0
                readonly property bool ready: root.busy || typed
                /// Ocupado e sem texto: o botão para o agente; com texto, envia (ou põe na fila).
                readonly property bool stops: root.busy && !typed
                Layout.alignment: Qt.AlignBottom
                Layout.bottomMargin: 9
                implicitWidth: 36
                implicitHeight: 36
                hoverEnabled: true
                enabled: ready
                Accessible.name: stops ? "Parar" : root.busy ? "Pôr na fila" : "Enviar"
                ToolTip.visible: hovered
                ToolTip.delay: 600
                ToolTip.text: stops ? "Parar a resposta" : root.busy ? "Pôr na fila: sai quando o agente terminar (Enter)" : "Enviar (Enter)"
                onClicked: stops ? root.stop() : root.submit()
                background: Rectangle {
                    radius: 18
                    color: !action.ready ? Theme.hover : action.down ? Theme.primaryDown : action.hovered ? Theme.primaryHover : Theme.primary
                }
                contentItem: Item {
                    Icon {
                        anchors.centerIn: parent
                        name: action.stops ? "stop" : root.busy ? "clock" : "arrow-up"
                        size: action.stops ? 14 : 18
                        color: action.ready ? Theme.primaryText : Theme.faint
                    }
                }
            }
        }
    }

    // Sugestões de menção, acima do campo; o foco do teclado fica no texto.
    Popup {
        id: popup
        parent: root
        x: 0
        y: -height - 8
        width: Math.min(440, root.width)
        height: Math.min(360, list.contentHeight + topPadding + bottomPadding)
        padding: 6
        focus: false
        closePolicy: Popup.CloseOnPressOutsideParent | Popup.CloseOnEscape
        onClosed: if (root.mentionStart >= 0) root.mentionStart = -1

        background: Rectangle {
            radius: Theme.radiusLarge
            color: Theme.raised
            border.width: 1
            border.color: Theme.borderStrong
        }

        contentItem: ListView {
            id: list
            clip: true
            model: suggestions
            currentIndex: 0
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 0
            section.property: "group"
            section.delegate: Text {
                required property string section
                width: list.width
                text: section
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
                font.weight: Font.DemiBold
                leftPadding: 10
                topPadding: 8
                bottomPadding: 4
            }
            delegate: Rectangle {
                id: suggestion
                required property int index
                required property string kind
                required property string mentionId
                required property string name
                required property string description
                required property string icon
                required property string tint
                width: ListView.view.width
                height: 50
                radius: Theme.radius
                color: ListView.isCurrentItem ? Theme.hover : Theme.raised
                Accessible.role: Accessible.ListItem
                Accessible.name: name

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 10
                    Avatar {
                        visible: suggestion.kind === "bot"
                        Layout.preferredWidth: 30
                        Layout.preferredHeight: 30
                        size: 30
                        icon: suggestion.icon || "flabot"
                        color: suggestion.tint
                    }
                    AppLogo {
                        visible: suggestion.kind === "app"
                        size: 30
                        icon: suggestion.icon
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                            Layout.fillWidth: true
                            text: suggestion.name
                            textFormat: Text.PlainText
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            visible: text !== ""
                            text: suggestion.description
                            textFormat: Text.PlainText
                            color: Theme.muted
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                }
                HoverHandler {
                    onHoveredChanged: if (hovered) list.currentIndex = suggestion.index
                }
                TapHandler {
                    onTapped: root.choose(suggestion.index)
                }
            }
        }
    }
}
