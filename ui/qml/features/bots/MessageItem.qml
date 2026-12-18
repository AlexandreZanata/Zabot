import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "Labels.js" as Labels

// Uma linha da conversa: carimbo de data e marca "NOVAS" (quando cabem) e a mensagem em si,
// conforme o tipo: do dono (com os badges das menções), do bot, aviso do zabot, cartão de pergunta
// ou cartão do zabot sobre um app (DEC-82).
Column {
    id: root
    property var bot: ({})
    property bool canAnswer: true
    signal answered(string card, int index)
    signal skipped(string card)
    signal other
    /// Cartão do zabot sobre um app: o dono aceitou (conectar ou permitir) ou disse "Agora não".
    signal appAccepted(string card, string cardKind, string subject)
    signal appDeclined(string card)
    /// O dono quer corrigir uma mensagem dele e mandar de novo (auditoria 8 item 12).
    signal editResend(string text)
    /// O dono quer abrir ou salvar um arquivo que o agente devolveu (DEC-173).
    signal openFile(string sha256, string name)
    signal saveFile(string sha256, string name)
    /// O dono fixou ou soltou a mensagem (DEC-175).
    signal pinToggled(string messageId, bool pinned)
    /// "Ramificar daqui" (DEC-251): um tópico novo com a conversa até esta mensagem.
    signal branchRequested(string messageId)
    /// O aviso de um ramo pede para abrir o tópico de origem (DEC-251).
    signal openTopicRequested(string topic)
    /// Começo do `subject` do aviso que liga um ramo à origem (`Chat.branchPrefix`).
    property string branchPrefix: ""

    required property string messageId
    required property string kind
    required property string text
    required property var options
    required property string card
    required property string answer
    required property string stamp
    required property bool firstNew
    required property var blocks
    required property string cardKind
    required property string subject
    required property var mentions
    required property bool held
    required property string time
    required property string relay
    required property string requestState
    required property var group
    /// Anexos do dono (DEC-98): `[{path, name, size, image}]`, `path` relativo à pasta do bot.
    required property var attachments
    /// Ferramentas que o agente usou no turno desta resposta: `[{id, title, status}]` (DEC-160).
    required property var tools
    /// Arquivos que o agente devolveu nesta resposta (DEC-173): `[{name, sha256, size, ready}]`.
    required property var files
    /// A mensagem está fixada (DEC-175).
    required property bool pinned
    /// A mensagem do dono responde a outra: `{author, text, blocks}`; vazio sem citação.
    required property var reply
    /// O dono quer responder a esta mensagem: quem disse e o texto.
    signal replyRequested(string author, string text)

    /// Cartão de ação do zabot (DEC-243, DEC-244): botões em vez de opções com letra.
    readonly property bool zabotAction: root.subject.startsWith("zabot:retry:") || root.subject.startsWith("zabot:finish:")
    readonly property string author: root.kind === "owner" ? qsTr("Você") : (root.bot.name || qsTr("Agente"))

    readonly property real bubbleMax: Math.min(920, width * 0.72)
    spacing: 12
    Accessible.role: Accessible.ListItem
    Accessible.name: (root.kind === "owner" ? "Você" : root.kind === "bot" ? (root.bot.name || "Agente") : "zabot")
                     + (root.time !== "" ? ", " + root.time : "") + ": " + root.text.slice(0, 400)

    Text {
        textFormat: Text.PlainText
        visible: root.stamp !== ""
        width: parent.width
        topPadding: 10
        bottomPadding: 6
        horizontalAlignment: Text.AlignHCenter
        text: root.stamp
        color: Theme.muted
        font.pixelSize: Theme.fontBody
    }

    Item {
        visible: root.firstNew
        width: parent.width
        height: 20
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: 1
            color: Theme.unread
            opacity: 0.7
        }
        Rectangle {
            anchors.centerIn: parent
            width: fresh.implicitWidth + 24
            height: parent.height
            color: Theme.bg
            Text {
                textFormat: Text.PlainText
                id: fresh
                anchors.centerIn: parent
                text: qsTr("NOVAS")
                color: Theme.unread
                font.pixelSize: Theme.fontSmall
                font.weight: Font.Bold
                font.letterSpacing: 0.8
            }
        }
    }

    Loader {
        id: body
        width: parent.width
        sourceComponent: root.kind === "owner" ? ownerBubble
                       : root.kind === "relay" ? relayRow
                       : root.kind === "notice" ? notice
                       : root.kind === "card" ? (root.cardKind !== "" ? appCard
                                                : root.card === "open" ? (root.zabotAction ? actionCard : openCard)
                                                : closedCard)
                       : botBubble

        // Copiar: o botão aparece ao lado da bolha com o mouse em cima, e o botão direito abre o
        // menu. Um trecho selecionado sai com Ctrl+C.
        readonly property bool copyable: root.kind === "owner" || root.kind === "bot"
        readonly property real edge: item && item.edge !== undefined ? item.edge : 0
        // Botão direito em qualquer ponto da mensagem, inclusive sobre o texto selecionável (que
        // fica com o botão esquerdo): abre o menu de ações.
        MouseArea {
            anchors.fill: parent
            z: 2
            enabled: body.copyable
            acceptedButtons: Qt.RightButton
            onClicked: mouse => copyMenu.popup()
        }
        // Marca de fixada, junto do horário.
        Icon {
            visible: body.copyable && root.pinned
            // Fora da bolha, no alto: à esquerda da do dono, à direita da do agente.
            x: root.kind === "owner" ? body.width - body.edge - width - 8 : body.edge + 8
            y: 8
            name: "pin"
            size: 13
            color: Theme.muted
        }
        AppMenu {
            id: copyMenu
            AppMenuItem {
                iconName: "reply"
                text: qsTr("Responder")
                onTriggered: root.replyRequested(root.author, root.text)
            }
            AppMenuItem {
                iconName: "copy"
                text: qsTr("Copiar mensagem")
                onTriggered: Actions.copy(root.text)
            }
            AppMenuItem {
                iconName: "copy"
                text: qsTr("Copiar como texto")
                onTriggered: Actions.copy(Markdown.plainText(root.text))
            }
            AppMenuItem {
                visible: root.kind === "owner"
                height: visible ? implicitHeight : 0
                iconName: "edit"
                text: qsTr("Editar e reenviar")
                onTriggered: root.editResend(root.text)
            }
            AppMenuItem {
                iconName: "branch"
                text: qsTr("Ramificar daqui")
                onTriggered: root.branchRequested(root.messageId)
            }
            AppMenuSeparator {}
            AppMenuItem {
                iconName: "pin"
                text: root.pinned ? qsTr("Desafixar") : qsTr("Fixar")
                onTriggered: root.pinToggled(root.messageId, !root.pinned)
            }
        }
    }

    // Os arquivos que o agente devolveu, sob a resposta (DEC-173).
    AgentFiles {
        visible: root.kind === "bot" && root.files && root.files.length > 0
        width: Math.min(root.bubbleMax, root.width) - 32
        x: 16
        files: root.files || []
        onOpen: (sha256, name) => root.openFile(sha256, name)
        onSave: (sha256, name) => root.saveFile(sha256, name)
    }

    // As ferramentas do turno, recolhidas sob a resposta (DEC-160).
    ToolRows {
        visible: root.kind === "bot" && root.tools && root.tools.length > 0
        width: Math.min(root.bubbleMax, root.width) - 32
        x: 16
        calls: root.tools || []
    }

    // O mouse em qualquer parte da mensagem mostra as ações embaixo dela.
    HoverHandler {
        id: over
    }

    // Ações ao passar o mouse, embaixo da mensagem: copiar, responder, "⋯" e o horário (DEC-133).
    // À esquerda nas do agente e à direita nas do dono. O espaço fica reservado para a lista não
    // pular quando aparecem.
    Item {
        visible: body.copyable
        width: parent.width
        height: 28
        Row {
            id: actions
            readonly property bool shown: over.hovered || copyMenu.opened
            anchors.verticalCenter: parent.verticalCenter
            x: root.kind === "owner" ? parent.width - width : 8
            layoutDirection: root.kind === "owner" ? Qt.RightToLeft : Qt.LeftToRight
            spacing: 2
            opacity: shown ? 1 : 0
            Behavior on opacity {
                NumberAnimation {
                    duration: 120
                }
            }
            IconButton {
                id: copyButton
                property bool done: false
                enabled: actions.shown
                implicitWidth: 28
                implicitHeight: 28
                iconName: done ? "check" : "copy"
                iconSize: 15
                tip: done ? qsTr("Copiado") : qsTr("Copiar mensagem")
                onClicked: {
                    Actions.copy(root.text)
                    done = true
                    copied.restart()
                }
                Timer {
                    id: copied
                    interval: 1600
                    onTriggered: copyButton.done = false
                }
            }
            IconButton {
                enabled: actions.shown
                implicitWidth: 28
                implicitHeight: 28
                iconName: "reply"
                iconSize: 15
                tip: qsTr("Responder")
                onClicked: root.replyRequested(root.author, root.text)
            }
            IconButton {
                id: moreButton
                enabled: actions.shown
                implicitWidth: 28
                implicitHeight: 28
                iconName: "more"
                iconSize: 15
                tip: qsTr("Mais ações")
                onClicked: copyMenu.popup(moreButton, 0, moreButton.height)
            }
            Text {
                visible: root.time !== ""
                height: 28
                leftPadding: 6
                rightPadding: 6
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText
                text: root.time
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
            }
        }
    }

    Component {
        id: ownerBubble
        Item {
            readonly property real edge: bubble.width
            implicitHeight: (shared.visible ? shared.height + 6 : 0) + bubble.height
                            + (heldHint.visible ? heldHint.implicitHeight + 4 : 0)
            // Os anexos, acima do balão: miniatura para imagem, cartão para o resto; o clique abre.
            Flow {
                id: shared
                anchors.right: parent.right
                width: root.bubbleMax
                visible: root.attachments.length > 0
                layoutDirection: Qt.RightToLeft
                spacing: 6
                Repeater {
                    model: root.attachments
                    AbstractButton {
                        id: sent
                        required property var modelData
                        readonly property string local: Bots.workdirPath(Chat.botId) + "/" + modelData.path
                        width: modelData.image ? 132 : Math.min(260, sentRow.implicitWidth + 20)
                        height: modelData.image ? 132 : 56
                        hoverEnabled: true
                        Accessible.name: modelData.name
                        ToolTip.visible: hovered
                        ToolTip.delay: 500
                        ToolTip.text: modelData.name + (modelData.size !== "" ? " · " + modelData.size : "")
                        // Pelo zabot: programas e atalhos abrem a pasta, não rodam.
                        onClicked: Actions.openFile("file:///" + local)
                        background: Rectangle {
                            radius: Theme.radiusLarge
                            color: sent.modelData.image ? Theme.hover : Theme.raised
                            border.width: sent.modelData.image ? 0 : 1
                            border.color: sent.hovered ? Theme.borderStrong : Theme.border
                            clip: true
                            Image {
                                anchors.fill: parent
                                visible: sent.modelData.image
                                source: sent.modelData.image ? "file:///" + sent.local : ""
                                sourceSize: Qt.size(Math.ceil(132 * Math.max(1, Screen.devicePixelRatio)), Math.ceil(132 * Math.max(1, Screen.devicePixelRatio)))
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                            }
                        }
                        contentItem: RowLayout {
                            id: sentRow
                            visible: !sent.modelData.image
                            spacing: 10
                            Rectangle {
                                Layout.leftMargin: 10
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
                                Layout.maximumWidth: 180
                                Layout.rightMargin: 10
                                spacing: 1
                                Text {
                                    Layout.fillWidth: true
                                    text: sent.modelData.name
                                    textFormat: Text.PlainText
                                    color: Theme.text
                                    font.pixelSize: Theme.fontBody
                                    font.weight: Font.Medium
                                    elide: Text.ElideMiddle
                                }
                                Text {
                                    visible: text !== ""
                                    text: sent.modelData.size
                                    textFormat: Text.PlainText
                                    color: Theme.muted
                                    font.pixelSize: Theme.fontSmall
                                }
                            }
                        }
                    }
                }
            }
            Rectangle {
                id: bubble
                anchors.right: parent.right
                y: shared.visible ? shared.height + 6 : 0
                width: Math.min(root.bubbleMax, Math.max(label.implicitWidth, badges.implicitWidth,
                                                         quote.visible ? quote.natural : 0) + 32)
                height: label.implicitHeight + (badges.visible ? badges.implicitHeight + 8 : 0)
                        + (quote.visible ? quote.height + 10 : 0) + 22
                radius: Math.min(Theme.radiusBubble, badges.visible || quote.visible ? Theme.radiusLarge : height / 2)
                color: root.bot.color || Theme.accent
                // Os badges das menções (DEC-82), como foram escolhidos no campo.
                Row {
                    id: badges
                    x: 16
                    y: 11
                    visible: root.mentions.length > 0
                    spacing: 6
                    Repeater {
                        model: root.mentions
                        MentionChip {
                            required property var modelData
                            kind: modelData.kind
                            mentionId: modelData.id
                            name: modelData.name
                        }
                    }
                }
                // A mensagem a que o dono respondeu: quem disse e o trecho, com uma barra ao lado.
                Item {
                    id: quote
                    readonly property real natural: Math.max(quoteAuthor.implicitWidth, quoteBody.natural) + 12
                    visible: root.reply && root.reply.text !== undefined
                    x: 16
                    y: 11 + (badges.visible ? badges.implicitHeight + 8 : 0)
                    width: parent.width - 32
                    height: visible ? Math.min(quoteAuthor.implicitHeight + 2 + quoteBody.implicitHeight, 140) : 0
                    clip: true
                    Rectangle {
                        width: 2
                        height: parent.height
                        radius: 1
                        color: Theme.textOnAccent
                        opacity: 0.6
                    }
                    Text {
                        id: quoteAuthor
                        x: 12
                        textFormat: Text.PlainText
                        text: root.reply && root.reply.author ? root.reply.author : ""
                        color: Theme.textOnAccent
                        opacity: 0.85
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.DemiBold
                    }
                    MarkdownView {
                        id: quoteBody
                        x: 12
                        y: quoteAuthor.implicitHeight + 2
                        width: parent.width - 12
                        blocks: root.reply && root.reply.blocks ? root.reply.blocks : []
                        textColor: Theme.textOnAccent
                        fontSize: Theme.fontBody
                        baseDir: Bots.workdirPath(Chat.botId)
                    }
                }
                TextEdit {
                    id: label
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 11
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    text: root.text
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.Wrap
                    readOnly: true
                    selectByMouse: true
                    color: Theme.textOnAccent
                    selectionColor: Theme.selectionOnAccent
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.Medium
                }
            }
            // A mensagem ainda não foi ao agente: espera o cartão do zabot logo abaixo.
            Text {
                textFormat: Text.PlainText
                id: heldHint
                visible: root.held
                anchors.right: parent.right
                anchors.top: bubble.bottom
                anchors.topMargin: 4
                text: qsTr("Aguardando sua resposta no cartão abaixo")
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
            }
        }
    }

    // Cartão do zabot sobre um app mencionado (DEC-82).
    Component {
        id: appCard
        Item {
            implicitHeight: zabotCard.implicitHeight
            AppCard {
                id: zabotCard
                width: Math.min(560, parent.width)
                cardKind: root.cardKind
                subject: root.subject
                question: root.text
                options: root.options
                status: root.card
                active: root.canAnswer
                onAccepted: root.appAccepted(root.messageId, root.cardKind, root.subject)
                onDeclined: root.appDeclined(root.messageId)
            }
        }
    }

    Component {
        id: botBubble
        Item {
            readonly property real edge: bubble.width
            implicitHeight: bubble.height
            Rectangle {
                id: bubble
                width: Math.min(root.bubbleMax, body.natural + 32)
                height: body.implicitHeight + 24
                radius: Math.min(Theme.radiusBubble, height / 2)
                color: root.bot.chatColor || Theme.surface
                MarkdownView {
                    id: body
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: 16
                    anchors.rightMargin: 16
                    blocks: root.blocks
                    baseDir: Bots.workdirPath(Chat.botId)
                    onLinkActivated: link => Actions.askOpen(link)
                }
            }
        }
    }

    // Conversa entre agentes (DEC-96).
    Component {
        id: relayRow
        RelayRow {
            relay: root.relay
            peer: root.subject
            text: root.text
            blocks: root.blocks
            time: root.time
            requestState: root.requestState
            group: root.group
        }
    }

    Component {
        id: notice
        Column {
            spacing: 4
            // Aviso de um ramo (DEC-251): leva de volta ao tópico de origem.
            readonly property string origin: root.branchPrefix !== "" && root.subject.startsWith(root.branchPrefix)
                                             ? root.subject.substring(root.branchPrefix.length) : ""
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: root.text
                textFormat: Text.PlainText
                color: Theme.muted
                font.pixelSize: Theme.fontBody
            }
            AppButton {
                visible: parent.origin !== ""
                anchors.horizontalCenter: parent.horizontalCenter
                kind: "ghost"
                iconName: "branch"
                implicitHeight: 30
                font.pixelSize: Theme.fontSmall
                text: qsTr("Abrir o tópico de origem")
                onClicked: root.openTopicRequested(parent.origin)
            }
        }
    }

    Component {
        id: openCard
        Item {
            implicitHeight: question.implicitHeight
            QuestionCard {
                id: question
                width: Math.min(680, parent.width)
                question: root.text
                options: root.options
                active: root.canAnswer
                onAnswered: index => root.answered(root.messageId, index)
                onSkipped: root.skipped(root.messageId)
                onOther: root.other()
            }
        }
    }

    Component {
        id: actionCard
        Item {
            implicitHeight: action.implicitHeight
            ActionCard {
                id: action
                width: Math.min(680, parent.width)
                question: root.text
                options: root.options
                active: root.canAnswer
                onAnswered: index => root.answered(root.messageId, index)
                onSkipped: root.skipped(root.messageId)
            }
        }
    }

    // Cartão já respondido ou ignorado: a pergunta apagada e o que o dono escolheu.
    Component {
        id: closedCard
        Item {
            implicitHeight: closed.height
            readonly property bool wasSkipped: root.card === "skipped"
            readonly property int chosen: {
                for (let i = 0; i < root.options.length; ++i) {
                    if (root.options[i].label === root.answer)
                        return i
                }
                return root.options.length
            }
            Rectangle {
                id: closed
                width: Math.min(680, parent.width)
                height: body.implicitHeight + 36
                radius: Theme.radiusBubble
                color: Theme.surface
                ColumnLayout {
                    id: body
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 20
                    anchors.topMargin: 18
                    spacing: 12
                    Text {
                        Layout.fillWidth: true
                        text: root.text
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: Theme.muted
                        font.pixelSize: Theme.fontTitle
                        font.weight: Font.DemiBold
                        lineHeight: 1.25
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 14
                        Rectangle {
                            width: 28
                            height: 28
                            radius: 7
                            color: wasSkipped ? Theme.hover : Theme.success
                            Text {
                                textFormat: Text.PlainText
                                anchors.centerIn: parent
                                text: wasSkipped ? "–" : Labels.letter(chosen)
                                color: wasSkipped ? Theme.muted : Theme.textOnSuccess
                                font.pixelSize: Theme.fontBody
                                font.weight: Font.Bold
                            }
                        }
                        Text {
                            Layout.fillWidth: true
                            text: wasSkipped ? "Ignorada" : root.answer
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            color: wasSkipped ? Theme.muted : Theme.text
                            font.pixelSize: Theme.fontTitle
                            font.weight: Font.Medium
                        }
                    }
                }
            }
        }
    }
}
