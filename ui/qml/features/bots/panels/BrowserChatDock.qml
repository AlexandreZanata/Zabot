import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Conversa com o agente por cima do navegador em tela cheia (DEC-91). De baixo para cima:
// - o campo "Mensagem para <agente>": Enter manda (pela fila, DEC-88); o botão vira "parar" quando o
//   agente trabalha e o campo está vazio; a seta abre ou fecha o cartão da resposta;
// - a pílula de andamento: o passo que o agente dá no navegador ("Clicando em “Entrar”", DEC-92)
//   ou o andamento da conversa, com "Assumir": o dono toma o navegador (o agente fica sem ação nele)
//   até "Devolver ao agente";
// - o cartão com a resposta mais recente do agente (ou o texto que ainda chega), que abre sozinho
//   quando chega resposta nova e fecha no X.
ColumnLayout {
    id: root
    property var bot: ({})
    /// A tela cheia está à vista (a resposta nova só abre o cartão então).
    property bool shown: true
    readonly property string botName: bot && bot.name ? bot.name : "o agente"
    readonly property bool busy: Chat.busy
    readonly property bool streaming: busy && Chat.partial !== ""
    property var reply: ({})
    property string seenReply: ""
    property bool replyOpen: false
    /// O passo atual do agente no navegador e se ele mexeu há pouco (DEC-92).
    property string agentStatus: ""
    property bool agentActive: false
    /// O dono está com o navegador.
    property bool ownerControl: false
    signal takeOver
    signal handBack

    spacing: 8

    function refresh() {
        const last = Chat.messages ? Chat.messages.lastOf("bot") : ({})
        reply = last || ({})
        const id = reply.messageId || ""
        if (id !== "" && id !== seenReply) {
            if (seenReply !== "" && shown)
                replyOpen = true
            seenReply = id
        }
    }
    function send() {
        const text = input.text.trim()
        if (text === "") {
            if (busy)
                Chat.stop()
            return
        }
        Chat.enqueue(text, [])
        input.text = ""
        replyOpen = true
    }

    Component.onCompleted: {
        refresh()
        seenReply = reply.messageId || "-"
    }
    onStreamingChanged: if (streaming && shown) replyOpen = true

    Connections {
        target: Chat.messages
        ignoreUnknownSignals: true
        function onRowsInserted() {
            root.refresh()
        }
        function onDataChanged() {
            root.refresh()
        }
        function onModelReset() {
            root.refresh()
        }
    }

    // Resposta do agente.
    Rectangle {
        id: card
        objectName: "browserReplyCard"
        Layout.fillWidth: true
        Layout.preferredHeight: Math.min(cardColumn.implicitHeight + 2 * Theme.pad, 320)
        visible: root.replyOpen && (root.streaming || (root.reply.text || "") !== "")
        radius: Theme.radiusLarge
        color: Theme.raised
        border.width: 1
        border.color: Theme.borderStrong
        clip: true

        ColumnLayout {
            id: cardColumn
            anchors.fill: parent
            anchors.margins: Theme.pad
            spacing: Theme.gap
            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Avatar {
                    size: 22
                    icon: root.bot.icon || "flabot"
                    color: root.bot.color || ""
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: root.botName
                    color: Theme.secondary
                    font.pixelSize: Theme.fontBody
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                IconButton {
                    implicitWidth: 26
                    implicitHeight: 26
                    iconSize: 14
                    iconName: "close"
                    tip: qsTr("Fechar")
                    onClicked: root.replyOpen = false
                }
            }
            Flickable {
                id: replyScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                implicitHeight: root.streaming ? partialText.implicitHeight : replyBody.implicitHeight
                contentHeight: implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollIndicator.vertical: ScrollIndicator {}
                // O texto que chega rola sozinho para o fim.
                onContentHeightChanged: if (root.streaming) contentY = Math.max(0, contentHeight - height)
                Text {
                    id: partialText
                    visible: root.streaming
                    width: replyScroll.width
                    text: Chat.partial
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: Theme.text
                    font.pixelSize: Theme.fontChat
                }
                MarkdownView {
                    id: replyBody
                    visible: !root.streaming
                    width: replyScroll.width
                    blocks: root.reply.blocks || []
                    fontSize: Theme.fontChat
                    baseDir: Bots.workdirPath(Chat.botId)
                    onLinkActivated: link => Actions.askOpen(link)
                }
            }
        }
    }

    // Andamento do agente.
    Rectangle {
        id: pill
        objectName: "browserWorkingPill"
        Layout.alignment: Qt.AlignHCenter
        visible: root.busy || root.ownerControl || root.agentActive
        implicitHeight: 40
        implicitWidth: pillRow.implicitWidth + 28
        radius: 20
        color: Theme.raised
        border.width: 1
        border.color: Theme.borderStrong
        RowLayout {
            id: pillRow
            anchors.centerIn: parent
            spacing: 10
            // Pontos em passos, não um indicador girando: animação contínua derruba os quadros da
            // página (DEC-94).
            TypingDots {
                visible: !root.ownerControl
                running: pill.visible && !root.ownerControl
                dot: 5
                color: Theme.text
            }
            Icon {
                visible: root.ownerControl
                name: "hand"
                size: 16
                color: Theme.text
            }
            Text {
                textFormat: Text.PlainText
                objectName: "browserPillText"
                Layout.maximumWidth: 360
                text: root.ownerControl ? "Você está no controle do navegador"
                    : root.agentActive && root.agentStatus !== "" ? root.agentStatus
                    : Chat.activityText !== "" ? Chat.activityText : "Trabalhando nisso…"
                color: Theme.text
                font.pixelSize: Theme.fontBody
                elide: Text.ElideRight
            }
            AbstractButton {
                id: takeOverButton
                objectName: "browserTakeOver"
                hoverEnabled: true
                implicitHeight: 28
                implicitWidth: takeOverText.implicitWidth + 4
                onClicked: root.ownerControl ? root.handBack() : root.takeOver()
                ToolTip.visible: hovered
                ToolTip.text: root.ownerControl ? "O agente volta a poder usar o navegador" : "Usar o navegador você mesmo: o agente não mexe nele até você devolver"
                ToolTip.delay: 500
                contentItem: Text {
                    id: takeOverText
                    text: root.ownerControl ? "Devolver ao agente" : "Assumir"
                    color: takeOverButton.hovered ? Theme.text : Theme.muted
                    font.pixelSize: Theme.fontBody
                    font.weight: Font.DemiBold
                    verticalAlignment: Text.AlignVCenter
                }
                background: Item {}
            }
        }
    }

    // Campo de mensagem.
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 48
        radius: 24
        color: Theme.raised
        border.width: 1
        border.color: input.activeFocus ? Theme.faint : Theme.borderStrong
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 6
            spacing: 8
            Avatar {
                size: 20
                icon: root.bot.icon || "flabot"
                color: root.bot.color || ""
            }
            TextField {
                id: input
                objectName: "browserChatInput"
                Layout.fillWidth: true
                placeholderText: "Mensagem para " + root.botName
                placeholderTextColor: Theme.placeholder
                color: Theme.text
                selectionColor: Theme.accent
                selectedTextColor: Theme.accentText
                font.pixelSize: Theme.fontChat
                selectByMouse: true
                background: Item {}
                onAccepted: root.send()
                Keys.onEscapePressed: root.replyOpen = false
            }
            IconButton {
                iconName: "chevron-down"
                rotation: root.replyOpen ? 0 : 180
                tip: root.replyOpen ? "Esconder a resposta" : "Ver a última resposta"
                enabled: root.streaming || (root.reply.text || "") !== ""
                onClicked: root.replyOpen = !root.replyOpen
            }
            AbstractButton {
                id: sendButton
                readonly property bool stops: root.busy && input.text.trim() === ""
                implicitWidth: 36
                implicitHeight: 36
                enabled: stops || input.text.trim() !== ""
                hoverEnabled: true
                onClicked: root.send()
                ToolTip.visible: hovered
                ToolTip.text: stops ? "Parar o agente" : root.busy ? "Mandar (entra na fila)" : "Mandar"
                ToolTip.delay: 500
                background: Rectangle {
                    radius: 18
                    color: sendButton.enabled ? Theme.primary : Theme.hover
                    opacity: sendButton.down ? 0.8 : 1
                }
                contentItem: Item {
                    Icon {
                        anchors.centerIn: parent
                        name: sendButton.stops ? "stop" : "arrow-up"
                        size: 18
                        color: sendButton.enabled ? Theme.primaryText : Theme.faint
                    }
                }
            }
        }
    }
}
