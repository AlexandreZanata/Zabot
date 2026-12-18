import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import Zabot

// A conversa com o agente aberto: mensagens, a resposta em andamento, a linha de estado e o campo
// de mensagem. Os cartões do zabot sobre apps mencionados (DEC-82) abrem aqui mesmo o diálogo de
// conexão.
Item {
    id: root
    property var bot: ({})
    /// O dono quer outro modelo depois de uma falha: a janela abre o seletor do agente.
    signal changeModel
    /// Abrir a conversa (e o tópico, se conhecido) dona de um pedido de aprovação.
    signal openTopic(string bot, string topic)

    /// Quem pode ser mencionado com `@`: os outros agentes e os apps do catálogo (conectados ou
    /// não), lidos dos dados.
    readonly property var mentionables: {
        Bots.revision
        Connectors.revision
        const out = []
        const bots = Bots.everyone()
        for (let i = 0; i < bots.length; ++i) {
            const b = bots[i]
            if (b.botId === root.bot.botId)
                continue
            out.push({
                kind: "bot",
                id: b.botId,
                name: b.name,
                description: b.title || b.instruction || "",
                icon: b.icon,
                color: b.color
            })
        }
        const apps = Connectors.available ? Connectors.all() : []
        for (let j = 0; j < apps.length; ++j) {
            const a = apps[j]
            out.push({
                kind: "app",
                id: a.id,
                name: a.name,
                description: a.tagline || "",
                icon: a.icon,
                color: ""
            })
        }
        return out
    }

    function focusInput() {
        composer.focusInput()
    }
    /// Mostra a mensagem `id` (da busca global, auditoria 8 item 15). O tópico pode ainda estar
    /// carregando: tenta de novo por alguns instantes.
    property string revealing: ""
    property int revealTries: 0
    function reveal(id) {
        revealing = id
        revealTries = 0
        revealTimer.restart()
    }
    Timer {
        id: revealTimer
        interval: 120
        repeat: true
        onTriggered: {
            const row = Chat.messages.rowOf(root.revealing)
            if (row >= 0) {
                list.follow = false
                list.positionViewAtIndex(row, ListView.Center)
            }
            root.revealTries += 1
            if (row >= 0 || root.revealTries > 25)
                stop()
        }
    }
    // A lista de mensagens fixadas (barra de cima) pede para mostrar uma mensagem (DEC-175).
    Connections {
        target: Chat
        function onRevealRequested(id) {
            root.reveal(id)
        }
    }
    /// Abre a busca nesta conversa.
    function find() {
        findBar.open()
    }
    function draft(text) {
        composer.draft(text)
    }
    /// O dono aceitou um cartão do zabot: permitir vai direto; conectar abre o diálogo e só
    /// responde o cartão quando a conexão termina.
    function acceptApp(card, cardKind, subject) {
        if (cardKind === "allow_app" || cardKind === "verify_account") {
            // Conta do agente (DEC-85): "Já verifiquei" reenvia a última mensagem.
            Chat.resolveApp(card, true)
            return
        }
        if (subject === "whatsapp") {
            // O WhatsApp do próprio zabot (DEC-117): vincula o número aqui mesmo.
            root.whatsappCard = card
            whatsappLink.begin()
            return
        }
        if (cardKind === "approve_app") {
            // A mensagem só segue depois da aprovação: a sessão nova já leva as ferramentas.
            root.approvingCard = card
            root.approvingApp = subject
            Connectors.approvePending(subject)
            return
        }
        connectDialog.card = card
        connectDialog.connectorId = subject
        connectDialog.begin()
    }

    ConnectDialog {
        id: connectDialog
        /// O cartão que espera esta conexão.
        property string card: ""
        info: {
            Connectors.revision
            return connectorId !== "" ? Connectors.connector(connectorId) : ({})
        }
    }
    /// Cartão "Conectar WhatsApp" esperando o número conectar.
    property string whatsappCard: ""
    WhatsAppLinkDialog {
        id: whatsappLink
        channel: WhatsApp
    }
    Connections {
        target: WhatsApp
        function onRevisionChanged() {
            if (root.whatsappCard === "")
                return
            const numbers = WhatsApp.numbers()
            for (let i = 0; i < numbers.length; ++i) {
                if (numbers[i].state === "online") {
                    const card = root.whatsappCard
                    root.whatsappCard = ""
                    whatsappLink.close()
                    Chat.resolveApp(card, true)
                    return
                }
            }
        }
    }
    // Arquivos que o agente devolveu (DEC-173): abrir sai da cópia temporária; salvar pede o destino.
    Connections {
        target: Chat
        function onAttachmentReady(file) {
            Actions.openFile(file)
        }
    }
    FileDialog {
        id: saveAttachmentDialog
        /// O arquivo à espera do destino.
        property string sha256: ""
        title: qsTr("Salvar arquivo")
        fileMode: FileDialog.SaveFile
        onAccepted: Chat.saveAttachment(sha256, selectedFile)
    }
    function saveAttachment(sha256, name) {
        saveAttachmentDialog.sha256 = sha256
        saveAttachmentDialog.selectedFile = name
        saveAttachmentDialog.open()
    }
    /// Cartão "Aprovar ferramentas" esperando `Connectors.approvePending`.
    property string approvingCard: ""
    property string approvingApp: ""
    Connections {
        target: Connectors
        function onPendingApproved(id) {
            if (root.approvingCard !== "" && id === root.approvingApp) {
                Chat.resolveApp(root.approvingCard, true)
                root.approvingCard = ""
                root.approvingApp = ""
            }
        }
        function onFailed() {
            root.approvingCard = ""
            root.approvingApp = ""
        }
        function onConnected(id) {
            if (connectDialog.card !== "" && id === connectDialog.connectorId) {
                Chat.resolveApp(connectDialog.card, true)
                connectDialog.card = ""
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ApprovalBanner {
            Layout.fillWidth: true
            openBot: root.bot.botId || ""
            onOpenOwner: (bot, topic) => root.openTopic(bot, topic)
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

        ListView {
            id: list
            anchors.fill: parent
            clip: true
            leftMargin: 16
            rightMargin: 16
            topMargin: 12
            bottomMargin: 8
            spacing: 12
            model: Chat.messages
            boundsBehavior: Flickable.StopAtBounds
            // As mensagens fora da tela ficam prontas: rolar não redesenha Markdown a cada passo.
            cacheBuffer: 1600
            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
                // Arrastar a barra é o dono escolhendo onde ler (DEC-133).
                onPressedChanged: {
                    if (pressed)
                        list.follow = false
                    else
                        list.settle()
                }
            }

            // A conversa acompanha o fim enquanto o dono não rolar para cima (DEC-133): mensagem
            // nova com ele lendo o histórico não o arrasta; conta como "novas" na pílula. Só o envio
            // do próprio dono, a troca de tópico e a pílula voltam a seguir o fim.
            property bool follow: true
            property int unseen: 0
            property int seenCount: 0
            function toEnd() {
                if (follow)
                    positionViewAtEnd()
            }
            function settle() {
                follow = atYEnd
                if (follow)
                    unseen = 0
            }
            function jumpToEnd() {
                follow = true
                unseen = 0
                positionViewAtEnd()
            }
            onMovementEnded: settle()
            onContentHeightChanged: Qt.callLater(toEnd)
            onHeightChanged: Qt.callLater(toEnd)
            onCountChanged: {
                if (!follow && count > seenCount)
                    unseen += count - seenCount
                seenCount = count
                Qt.callLater(toEnd)
            }
            Connections {
                target: Chat
                function onTopicChanged() {
                    list.seenCount = list.count
                    list.jumpToEnd()
                }
            }
            WheelHandler {
                onWheel: event => {
                    list.flick(0, event.angleDelta.y * 8)
                    if (event.angleDelta.y > 0)
                        list.follow = false
                    else
                        Qt.callLater(list.settle)
                }
            }

            // Tópico recém-aberto: nada para mostrar ainda.
            Column {
                anchors.centerIn: parent
                visible: list.count === 0 && Chat.partial === "" && !Chat.busy && root.bot.botId !== undefined
                spacing: 12
                Avatar {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 72
                    icon: root.bot.icon || "flabot"
                    color: root.bot.color || ""
                    blinking: true
                }
                Text {
                    textFormat: Text.PlainText
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Novo tópico com " + (root.bot.name || "")
                    color: Theme.text
                    font.pixelSize: Theme.fontHeading
                    font.weight: Font.DemiBold
                }
                Text {
                    textFormat: Text.PlainText
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Um assunto separado, com o mesmo agente, as mesmas instruções e memórias.")
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                }
            }

            delegate: MessageItem {
                width: ListView.view.width - 32
                bot: root.bot
                canAnswer: !Chat.busy
                onAnswered: (card, index) => Chat.answer(card, index)
                onSkipped: card => Chat.skip(card)
                onOther: composer.focusInput()
                onAppAccepted: (card, cardKind, subject) => root.acceptApp(card, cardKind, subject)
                onAppDeclined: card => Chat.resolveApp(card, false)
                onOpenFile: (sha256, name) => Chat.openAttachment(sha256, name)
                onSaveFile: (sha256, name) => root.saveAttachment(sha256, name)
                onPinToggled: (messageId, pinned) => Chat.pin(messageId, pinned)
                branchPrefix: Chat.branchPrefix
                onBranchRequested: messageId => Chat.branchFrom(messageId)
                onOpenTopicRequested: topic => Chat.selectTopic(topic)
                onReplyRequested: (author, text) => composer.startReply(author, text)
                // Editar e reenviar (auditoria 8 item 12): o texto volta ao campo para corrigir.
                onEditResend: text => {
                    composer.restore({ text: text, mentions: [] })
                    composer.focusInput()
                }
            }

            footer: Column {
                width: list.width - 32
                spacing: 12
                topPadding: list.count > 0 ? 12 : 0

                // Resposta em andamento, ainda não gravada.
                Rectangle {
                    visible: Chat.partial !== ""
                    width: Math.min(Math.min(920, parent.width * 0.72), streaming.natural + 32)
                    height: streaming.implicitHeight + 24
                    radius: Math.min(Theme.radiusBubble, height / 2)
                    color: Theme.surface
                    MarkdownView {
                        id: streaming
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16
                        blocks: Chat.partialBlocks
                        baseDir: Bots.workdirPath(Chat.botId)
                        onLinkActivated: link => Actions.askOpen(link)
                    }
                }
                // Pedidos de aprovação deste bot vindos de outro tópico dele (DEC-84). Os do tópico
                // aberto ficam no cartão de pedidos acima do campo (DEC-264).
                Repeater {
                    model: Approvals.pending.filter(a => (a.bot || "") !== "" && a.bot === (root.bot.botId || "")
                                                    && (a.topic || "") !== "" && a.topic !== Chat.topicId)
                    delegate: ApprovalCard {
                        required property var modelData
                        width: Math.min(720, list.width - 32)
                        approval: modelData
                        onApproved: Approvals.approve(modelData.id)
                        onDenied: Approvals.deny(modelData.id)
                        onRemembered: scope => Approvals.approve(modelData.id, scope)
                    }
                }
                // As ferramentas do turno em andamento (DEC-160), abertas: o dono vê o que roda.
                ToolRows {
                    visible: Chat.busy && Chat.tools.length > 0
                    width: Math.min(720, parent.width)
                    calls: Chat.tools
                }
                StatusLine {
                    visible: Chat.activityText !== ""
                    bot: root.bot
                    text: Chat.activityText
                    since: Chat.turnStarted
                    tool: Chat.currentTool
                    waiting: Chat.cardOpen || Chat.activity === "awaiting_approval"
                }
                // Falha do turno (DEC-133): o motivo, e o que dá para fazer a seguir.
                Rectangle {
                    visible: Chat.activity === "failed" && Chat.failure !== ""
                    width: Math.min(720, parent.width)
                    height: failureColumn.implicitHeight + 24
                    radius: Theme.radius
                    color: Theme.surface
                    border.width: 1
                    border.color: Theme.danger
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: "A resposta falhou: " + Chat.failure
                    Column {
                        id: failureColumn
                        x: 14
                        y: 12
                        width: parent.width - 28
                        spacing: 10
                        Text {
                            textFormat: Text.PlainText
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: Chat.failure
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                        }
                        Row {
                            spacing: Theme.gap
                            AppButton {
                                text: qsTr("Tentar de novo")
                                kind: "secondary"
                                Accessible.name: qsTr("Tentar de novo: manda a última mensagem outra vez")
                                enabled: !Chat.busy
                                onClicked: {
                                    const last = Chat.messages.lastOf("owner")
                                    if (last.text) {
                                        list.jumpToEnd()
                                        Chat.enqueue(last.text, [])
                                    }
                                }
                            }
                            AppButton {
                                text: qsTr("Trocar modelo")
                                kind: "ghost"
                                onClicked: root.changeModel()
                            }
                        }
                    }
                }
                Item {
                    width: 1
                    height: 4
                }
            }
        }

        // Busca nesta conversa (Ctrl+F; auditoria 8 item 15): começa na ocorrência mais nova; Enter
        // sobe para a anterior, Shift+Enter desce, Esc fecha.
        Rectangle {
            id: findBar
            property var hits: []
            property int at: -1
            visible: false
            z: 5
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: 10
            width: Math.min(400, parent.width - 20)
            height: 48
            radius: Theme.radius
            color: Theme.raised
            border.width: 1
            border.color: Theme.borderStrong
            Accessible.role: Accessible.Dialog
            Accessible.name: qsTr("Buscar na conversa")

            function open() {
                visible = true
                findField.forceActiveFocus()
                findField.selectAll()
            }
            function close() {
                visible = false
                hits = []
                at = -1
                composer.focusInput()
            }
            function run() {
                hits = findField.text.trim() === "" ? [] : Chat.messages.find(findField.text)
                at = hits.length - 1
                show()
            }
            function step(delta) {
                if (hits.length === 0)
                    return
                at = (at + delta + hits.length) % hits.length
                show()
            }
            function show() {
                if (at < 0)
                    return
                list.follow = false
                list.positionViewAtIndex(hits[at], ListView.Center)
            }
            Connections {
                target: Chat
                function onTopicChanged() {
                    if (findBar.visible)
                        findBar.run()
                }
            }
            Timer {
                id: findDelay
                interval: 200
                onTriggered: findBar.run()
            }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 4
                anchors.rightMargin: 6
                spacing: 2
                AppTextField {
                    id: findField
                    Layout.fillWidth: true
                    implicitHeight: 38
                    font.pixelSize: Theme.fontBody
                    placeholderText: qsTr("Buscar na conversa")
                    Accessible.name: placeholderText
                    onTextChanged: findDelay.restart()
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_Escape) {
                            findBar.close()
                            event.accepted = true
                        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            if (findDelay.running) {
                                findDelay.stop()
                                findBar.run()
                            } else {
                                findBar.step(event.modifiers & Qt.ShiftModifier ? 1 : -1)
                            }
                            event.accepted = true
                        }
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    text: findField.text.trim() === "" ? "" : findBar.hits.length === 0 ? qsTr("nada")
                          : qsTr("%1 de %2").arg(findBar.hits.length - findBar.at).arg(findBar.hits.length)
                    color: Theme.muted
                    font.pixelSize: Theme.fontSmall
                }
                IconButton {
                    iconName: "up"
                    tip: qsTr("Anterior")
                    Accessible.name: tip
                    enabled: findBar.hits.length > 0
                    onClicked: findBar.step(-1)
                }
                IconButton {
                    iconName: "chevron-down"
                    tip: qsTr("Próxima")
                    Accessible.name: tip
                    enabled: findBar.hits.length > 0
                    onClicked: findBar.step(1)
                }
                IconButton {
                    iconName: "close"
                    tip: qsTr("Fechar a busca")
                    Accessible.name: tip
                    onClicked: findBar.close()
                }
            }
        }
        Shortcut {
            sequence: StandardKey.Find
            enabled: root.visible
            onActivated: findBar.open()
        }
        // Esc para o agente (auditoria 8 item 12), quando nada mais na tela usa o Esc.
        Shortcut {
            sequence: "Esc"
            enabled: root.visible && Chat.busy && !findBar.visible && !composer.suggesting && !composer.replying
                     && !requestsCard.activeFocus
            onActivated: Chat.stop()
        }

        // "Ir para o fim": aparece quando o dono rolou para cima; conta o que chegou desde então.
        AppButton {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 12
            visible: !list.follow && !list.atYEnd
            kind: list.unseen > 0 ? "accent" : "secondary"
            text: list.unseen > 0 ? (list.unseen === 1 ? "1 nova mensagem" : list.unseen + " novas mensagens")
                                  : "Ir para o fim"
            Accessible.name: text
            onClicked: list.jumpToEnd()
        }
        }

        // Pedidos a colegas desta conversa (DEC-96).
        TeamStrip {
            Layout.fillWidth: true
            Layout.leftMargin: 18
            Layout.rightMargin: 18
            Layout.bottomMargin: 6
            items: Chat.requests
            onCancel: id => Chat.cancelRequest(id)
        }

        // Fila de envio (DEC-170): mensagens à espera de o agente terminar, guardadas pelo serviço.
        QueueStrip {
            Layout.fillWidth: true
            Layout.leftMargin: 18
            Layout.rightMargin: 18
            Layout.bottomMargin: 6
            items: Chat.queue
            paused: Chat.queuePaused
            reason: Chat.queueReason
            busy: Chat.busy
            steerable: Chat.steerable
            steering: Chat.steering
            onSteer: id => Chat.steerQueued(id)
            onRemove: id => Chat.unqueue(id)
            onMoveUp: (id, position) => Chat.moveQueued(id, position)
            onPause: Chat.pauseQueue()
            onEdit: id => {
                const taken = Chat.takeQueued(id)
                if (composer.text !== "")
                    Chat.enqueue(composer.text, composer.mentions)
                composer.restore(taken)
                composer.focusInput()
            }
            onResume: Chat.resumeQueue()
        }

        // Pergunta rápida (DEC-252): pergunta ao agente fora da conversa, sem ferramentas; a resposta
        // fica neste painel e não entra no histórico.
        Rectangle {
            id: aside
            property bool open: false
            readonly property string state_: Chat.asideState
            Layout.fillWidth: true
            Layout.leftMargin: 18
            Layout.rightMargin: 18
            Layout.bottomMargin: 6
            Layout.preferredHeight: asideColumn.implicitHeight + 24
            Layout.maximumHeight: 360
            visible: open || state_ !== ""
            radius: Theme.radius
            color: Theme.raised
            border.width: 1
            border.color: Theme.borderStrong
            Accessible.role: Accessible.Pane
            Accessible.name: qsTr("Pergunta rápida")

            function show() {
                open = true
                asideField.text = ""
                asideField.forceActiveFocus()
            }
            function close() {
                open = false
                Chat.dismissAside()
                composer.focusInput()
            }
            function ask() {
                const text = asideField.text.trim()
                if (text === "")
                    return
                Chat.askAside(text)
                asideField.text = ""
            }
            Connections {
                target: Chat
                function onTopicChanged() {
                    aside.open = false
                }
            }

            ColumnLayout {
                id: asideColumn
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.gap
                    Icon {
                        name: "spark"
                        size: 14
                        color: Theme.muted
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: aside.state_ === "" ? qsTr("Pergunta rápida: fora da conversa, sem ferramentas")
                                                  : aside.state_ === "asking" ? qsTr("Perguntando…")
                                                  : Chat.asideQuestion
                        color: Theme.muted
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideRight
                    }
                    IconButton {
                        implicitWidth: 26
                        implicitHeight: 26
                        iconSize: 14
                        iconName: "close"
                        tip: qsTr("Fechar")
                        Accessible.name: qsTr("Fechar a pergunta rápida")
                        onClicked: aside.close()
                    }
                }
                ScrollView {
                    visible: aside.state_ === "answered" || aside.state_ === "failed"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: Math.min(answerText.implicitHeight, 220)
                    clip: true
                    TextEdit {
                        id: answerText
                        width: aside.width - 24
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.Wrap
                        textFormat: TextEdit.PlainText
                        text: Chat.asideAnswer
                        color: aside.state_ === "failed" ? Theme.danger : Theme.text
                        font.pixelSize: Theme.fontBody
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.gap
                    AppTextField {
                        id: asideField
                        Layout.fillWidth: true
                        implicitHeight: 36
                        font.pixelSize: Theme.fontBody
                        placeholderText: aside.state_ === "" ? qsTr("O que você quer saber?") : qsTr("Outra pergunta")
                        Accessible.name: qsTr("Pergunta rápida")
                        Keys.onPressed: event => {
                            if (event.key === Qt.Key_Escape) {
                                aside.close()
                                event.accepted = true
                            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                aside.ask()
                                event.accepted = true
                            }
                        }
                    }
                    AppButton {
                        text: qsTr("Perguntar")
                        kind: "secondary"
                        implicitHeight: 36
                        enabled: asideField.text.trim() !== "" && aside.state_ !== "asking"
                        onClicked: aside.ask()
                    }
                }
            }
        }
        // Pedidos do tópico (aprovações e a pergunta do agente) num cartão só, à vista (DEC-264).
        RequestsCard {
            id: requestsCard
            Layout.fillWidth: true
            Layout.leftMargin: 18
            Layout.rightMargin: 18
            Layout.bottomMargin: 6
            botId: root.bot.botId || ""
            busy: Chat.busy
            onLeave: composer.focusInput()
        }

        Composer {
            id: composer
            onUpFromEmpty: {
                if (requestsCard.visible)
                    requestsCard.focusCard()
            }
            // DEC-261: o foco no campo já sobe o agente do tópico, se ainda não está de pé.
            onFocused: Chat.warm()
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Layout.rightMargin: 10
            Layout.bottomMargin: 12
            busy: Chat.busy
            candidates: root.mentionables
            placeholder: Chat.cardOpen ? "Digite sua resposta" : "Mensagem para " + (root.bot.name || "o agente") + " (@ para mencionar)"
            onSend: (text, mentions, files) => {
                list.jumpToEnd()
                if (files.length > 0)
                    Chat.sendWithFiles(text, files, Bots.workdirPath(Chat.botId), mentions)
                else
                    Chat.enqueue(text, mentions)
            }
            onEdited: (text, mentions) => Chat.saveDraft(text, mentions)
            // O rascunho de cada tópico volta ao abri-lo (e ao reabrir o app).
            Connections {
                target: Chat
                function onTopicChanged() {
                    composer.reply = null
                    composer.restore(Chat.draft())
                }
            }
            Component.onCompleted: restore(Chat.draft())
            // Envio que falhou depois de o campo ser limpo: o texto volta (DEC-133).
            Connections {
                target: Chat
                function onDraftReturned(saved) {
                    composer.restore(saved)
                }
            }
            onStop: Chat.stop()
            // Ocupação do contexto, compactação e "Novo chat" (DEC-171, DEC-174).
            trailing: [
                IconButton {
                    implicitWidth: 32
                    implicitHeight: 32
                    iconSize: 16
                    iconName: "spark"
                    tip: qsTr("Pergunta rápida (fora da conversa)")
                    Accessible.name: tip
                    active: aside.visible
                    onClicked: aside.visible ? aside.close() : aside.show()
                },
                ContextRing {
                    percent: Chat.contextSize > 0 ? Chat.contextPercent : -1
                    used: Chat.contextUsed
                    size: Chat.contextSize
                    breakdown: Chat.contextBreakdown
                    threshold: Chat.compactAt
                    compactions: Chat.compactions
                    stalled: Chat.contextStalled
                    busy: Chat.busy
                    onCompact: Chat.compactNow()
                    onThresholdChosen: percent => Chat.setCompactAt(percent)
                    onNewChat: Chat.newChat()
                }
            ]
        }
    }
}
