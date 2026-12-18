import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Vincular um número do WhatsApp (DEC-97) ou um bot do Telegram (DEC-101) ou do Discord (DEC-240),
// em dois passos: (1) que número é e como vincular, por código QR ou por código digitado no
// celular (ou o token do bot); (2) o Orquestrador da plataforma, com o modelo, se ainda não
// existe. No meio, o Telegram tem "Vincular um chat" (DEC-241; `startAt("chat", conta)` abre
// direto nele) e o Discord, adicionar o bot a um servidor pelo convite do OAuth2.
// `startAt("agent")` abre direto no passo do Orquestrador.
Popup {
    id: root
    /// O canal (DEC-101, DEC-240): `WhatsApp`, `Telegram` ou `Discord`.
    property var channel: WhatsApp
    readonly property bool telegram: channel.platform === "telegram"
    readonly property bool discord: channel.platform === "discord"
    /// A conta é um bot (Telegram, Discord): vincula pelo token e é sempre dedicada.
    readonly property bool botAccount: channel.dedicatedOnly
    /// `link`, `install` (só no Discord) ou `agent`.
    property string step: "link"
    /// A conta do passo "chat" (Telegram, DEC-241).
    property string chatNumber: ""
    /// Aberto por `begin`: o cabeçalho mostra os passos.
    property bool flow: false
    /// O bot recém-vinculado (o passo de adicionar ao servidor usa o ID dele).
    property string linkedId: ""
    readonly property string installUrl: {
        root.channel.revision
        const found = root.channel.numbers().find(n => n.id === root.linkedId)
        return found ? root.channel.installUrl(found.phone) : ""
    }
    readonly property int stepCount: discord || telegram ? 3 : 2
    readonly property int stepIndex: step === "link" ? 1 : step === "install" || step === "chat" ? 2 : stepCount
    property bool personal: true
    property string mode: "qr"
    property bool asked: false
    property bool copied: false
    property bool busy: false
    property string error: ""
    property string agent: ""
    property string model: ""
    property string effort: ""
    signal openBot(string id)

    readonly property var status: {
        root.channel.revision
        return root.channel.linkStatus()
    }
    readonly property string problem: error !== "" ? error : (status.error || "")
    readonly property bool waiting: status.active === true

    function begin() {
        step = "link"
        flow = true
        error = ""
        asked = false
        copied = false
        phone.text = ""
        token.text = ""
        // O mesmo diálogo serve aos canais: o modo de um não fica para o outro.
        linkedId = ""
        if (botAccount) {
            mode = "token"
            personal = false
        } else {
            mode = "qr"
            personal = true
        }
        open()
        if (mode === "qr")
            start()
    }
    function startAt(which, number) {
        step = which
        flow = false
        error = ""
        chatNumber = number || ""
        chatSteps.reset()
        pickDefault()
        open()
    }
    /// Depois do chat vinculado (ou de pular): o Orquestrador, se ainda não há.
    function afterChat() {
        error = ""
        if (root.channel.orchestrator() === "") {
            step = "agent"
            pickDefault()
        } else {
            close()
        }
    }
    function start() {
        error = ""
        asked = true
        copied = false
        root.channel.link(mode, mode === "token" ? token.text : phone.text)
    }
    function pickDefault() {
        const choice = Bots.defaultChoice
        agent = choice.agent || ""
        model = choice.model || ""
        effort = choice.effort || ""
    }
    function linked(id) {
        if (!botAccount)
            root.channel.setSetting(id, "personal", personal)
        root.channel.cancelLink()
        if (telegram) {
            chatNumber = id
            chatSteps.reset()
            step = "chat"
            return
        }
        if (discord) {
            linkedId = id
            step = "install"
            return
        }
        afterLink()
    }
    function afterLink() {
        if (root.channel.orchestrator() === "") {
            step = "agent"
            pickDefault()
        } else {
            close()
        }
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(560, parent ? parent.width - 48 : 560)
    modal: true
    focus: true
    padding: Theme.padLarge
    closePolicy: Popup.CloseOnEscape

    onClosed: {
        if (step === "link")
            root.channel.cancelLink()
        busy = false
        // O token do @BotFather não fica no campo depois de fechar.
        token.text = ""
    }
    onStatusChanged: {
        if (opened && step === "link" && (status.linked || "") !== "")
            linked(status.linked)
    }

    Connections {
        target: root.channel
        enabled: root.opened
        function onFailed(message) {
            root.busy = false
            root.error = message
        }
        function onChatLinked(number, name, group) {
            if (root.step === "chat" && number === root.chatNumber)
                root.afterChat()
        }
        function onOrchestratorReady(id) {
            root.busy = false
            // O Orquestrador nasce no canal, fora da tela de bots: a lista relê para mostrá-lo.
            Bots.refresh()
            root.close()
            root.openBot(id)
        }
    }
    Timer {
        id: copiedTimer
        interval: 1600
        onTriggered: root.copied = false
    }

    Overlay.modal: Rectangle {
        color: Theme.scrim
    }
    background: Rectangle {
        radius: Theme.radiusLarge
        color: Theme.bg
        border.width: 1
        border.color: Theme.borderStrong
    }

    component Choice: AbstractButton {
        id: choice
        property string heading
        property string detail
        property bool chosen: false
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        implicitHeight: choiceText.implicitHeight + 28
        hoverEnabled: true
        Accessible.name: heading
        background: Rectangle {
            radius: Theme.radius
            color: choice.chosen ? Theme.raised : choice.hovered ? Theme.hover : Theme.surface
            border.width: choice.chosen ? 2 : 1
            border.color: choice.chosen ? Theme.accent : Theme.border
        }
        contentItem: ColumnLayout {
            id: choiceText
            spacing: 4
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.leftMargin: 14
                Layout.rightMargin: 14
                Layout.topMargin: 2
                text: choice.heading
                color: Theme.text
                font.pixelSize: Theme.fontChat
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.leftMargin: 14
                Layout.rightMargin: 14
                text: choice.detail
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
                lineHeight: 1.2
            }
        }
    }
    component StepLine: RowLayout {
        id: line
        property int number: 1
        property string text
        Layout.fillWidth: true
        spacing: Theme.gap
        Rectangle {
            Layout.alignment: Qt.AlignTop
            implicitWidth: 22
            implicitHeight: 22
            radius: 11
            color: Theme.hover
            Text {
                textFormat: Text.PlainText
                anchors.centerIn: parent
                text: line.number
                color: Theme.text
                font.pixelSize: Theme.fontSmall
                font.weight: Font.DemiBold
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: line.text
            color: Theme.secondary
            font.pixelSize: Theme.fontBody
            wrapMode: Text.Wrap
            lineHeight: 1.2
        }
    }

    contentItem: ColumnLayout {
        spacing: Theme.pad

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.gap
            AppLogo {
                icon: root.channel.platform
                size: 36
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0
                Text {
                    textFormat: Text.PlainText
                    text: root.step === "link" ? (root.discord ? "Conectar um bot do Discord" : root.telegram ? "Conectar um bot do Telegram" : "Vincular um número do WhatsApp")
                        : root.step === "install" ? "Adicionar o bot a um servidor"
                        : root.step === "chat" ? "Vincular um chat do Telegram"
                        : "Adicionar o Orquestrador do " + root.channel.name
                    color: Theme.text
                    font.pixelSize: Theme.fontHeading
                    font.weight: Font.DemiBold
                }
                Text {
                    textFormat: Text.PlainText
                    visible: text !== ""
                    text: root.telegram && !root.flow ? "" : "Passo " + root.stepIndex + " de " + root.stepCount
                    color: Theme.faint
                    font.pixelSize: Theme.fontSmall
                }
            }
            IconButton {
                Layout.alignment: Qt.AlignTop
                iconName: "close"
                tip: qsTr("Fechar")
                onClicked: root.close()
            }
        }

        // Passo 1: o número e o jeito de vincular.
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.step === "link"
            spacing: Theme.pad

            RowLayout {
                Layout.fillWidth: true
                visible: !root.botAccount
                spacing: Theme.gap
                Choice {
                    heading: qsTr("Meu número pessoal")
                    detail: qsTr("Seu chat “Mensagem para você mesmo” e as pessoas que você permitir falam com o zabot.")
                    chosen: root.personal
                    onClicked: root.personal = true
                }
                Choice {
                    heading: qsTr("Um número só para o zabot")
                    detail: qsTr("Quem você permitir fala com o zabot; outras pessoas recebem um código para passar a você.")
                    chosen: !root.personal
                    onClicked: root.personal = false
                }
            }

            SegmentedTabs {
                visible: !root.botAccount
                tabs: [{ key: "qr", title: qsTr("Código QR") }, { key: "code", title: qsTr("Código de telefone") }]
                current: root.mode
                onPicked: key => {
                    if (key === root.mode)
                        return
                    root.mode = key
                    root.channel.cancelLink()
                    root.asked = false
                    root.error = ""
                    if (key === "qr")
                        root.start()
                }
            }

            // QR.
            RowLayout {
                Layout.fillWidth: true
                visible: root.mode === "qr"
                spacing: Theme.padLarge
                Item {
                    implicitWidth: 232
                    implicitHeight: 232
                    QrCode {
                        anchors.fill: parent
                        visible: (root.status.matrix || []).length > 0
                        matrix: root.status.matrix || []
                    }
                    Rectangle {
                        anchors.fill: parent
                        visible: (root.status.matrix || []).length === 0
                        radius: Theme.radius
                        color: Theme.surface
                        border.width: 1
                        border.color: Theme.border
                        ColumnLayout {
                            anchors.centerIn: parent
                            width: parent.width - 32
                            spacing: Theme.gap
                            TypingDots {
                                Layout.alignment: Qt.AlignHCenter
                                visible: root.waiting
                                running: visible
                            }
                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: root.problem !== "" ? root.problem : root.waiting ? "Gerando o código…" : ""
                                color: root.problem !== "" ? Theme.danger : Theme.muted
                                font.pixelSize: Theme.fontSmall
                                wrapMode: Text.Wrap
                            }
                            AppButton {
                                Layout.alignment: Qt.AlignHCenter
                                visible: !root.waiting
                                iconName: "refresh"
                                text: qsTr("Gerar outro código")
                                onClicked: root.start()
                            }
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    spacing: Theme.pad
                    StepLine {
                        number: 1
                        text: qsTr("Abra o WhatsApp no seu celular")
                    }
                    StepLine {
                        number: 2
                        text: qsTr("Toque em Configurações, depois em Dispositivos conectados e depois em Conectar dispositivo")
                    }
                    StepLine {
                        number: 3
                        text: qsTr("Aponte o celular para este código")
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: (root.status.matrix || []).length > 0
                        text: qsTr("Aguardando o celular. O código troca sozinho a cada 20 segundos.")
                        color: Theme.faint
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.Wrap
                    }
                }
            }

            // Telegram: o token do bot criado no @BotFather. Discord: o token do bot do aplicativo
            // criado no Developer Portal.
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.mode === "token"
                spacing: Theme.pad
                StepLine {
                    number: 1
                    text: root.discord ? qsTr("No Developer Portal do Discord, clique em New Application e dê um nome ao bot")
                                       : qsTr("No Telegram, abra o @BotFather e envie /newbot")
                }
                StepLine {
                    number: 2
                    text: root.discord ? qsTr("Abra Bot, ligue a Message Content Intent, clique em Reset Token e copie o token")
                                       : qsTr("Escolha o nome do bot e o usuário dele (termina em bot)")
                }
                StepLine {
                    number: 3
                    text: root.discord ? qsTr("Cole o token aqui") : qsTr("Copie o token que o BotFather mandar e cole aqui")
                }
                AppButton {
                    kind: "ghost"
                    iconName: "external"
                    text: root.discord ? qsTr("Abrir o Developer Portal") : qsTr("Abrir o @BotFather")
                    onClicked: Qt.openUrlExternally(root.discord ? "https://discord.com/developers/applications" : "https://t.me/BotFather")
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.gap
                    AppTextField {
                        id: token
                        Layout.fillWidth: true
                        echoMode: TextInput.Password
                        placeholderText: root.discord ? qsTr("MTIz….Gab….xyz…") : qsTr("123456789:AA…")
                        Accessible.name: qsTr("Token do bot")
                        onAccepted: if (text.trim() !== "" && !root.waiting) root.start()
                    }
                    AppButton {
                        kind: "primary"
                        text: root.waiting ? "Conferindo…" : "Conectar"
                        enabled: token.text.trim() !== "" && !root.waiting
                        onClicked: root.start()
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: root.problem !== "" ? root.problem
                          : root.discord ? "O token fica no cofre do sistema, nunca em log. Depois, quem escrever para o bot recebe um código, e você aprova em Solicitações. Assim, só quem você aprovar fala com os seus agentes."
                          : "Depois, você vincula a sua conversa com o bot, ou um grupo, com um toque. Só os chats vinculados falam com os seus agentes."
                    color: root.problem !== "" ? Theme.danger : Theme.muted
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.Wrap
                }
            }

            // Código digitado no celular.
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.mode === "code"
                spacing: Theme.pad
                RowLayout {
                    Layout.fillWidth: true
                    visible: (root.status.code || "") === ""
                    spacing: Theme.gap
                    AppTextField {
                        id: phone
                        Layout.fillWidth: true
                        placeholderText: "+55 11 91234-5678"
                        inputMethodHints: Qt.ImhDialableCharactersOnly
                        onAccepted: if (text.trim() !== "" && !root.waiting) root.start()
                    }
                    AppButton {
                        kind: "primary"
                        text: root.waiting ? "Gerando…" : "Gerar código"
                        enabled: phone.text.trim() !== "" && !root.waiting
                        onClicked: root.start()
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: (root.status.code || "") === ""
                    text: root.problem !== "" ? root.problem : "Digite o número de telefone com o código do país."
                    color: root.problem !== "" ? Theme.danger : Theme.muted
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.Wrap
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    visible: (root.status.code || "") !== ""
                    spacing: Theme.pad
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: 84
                        radius: Theme.radiusLarge
                        color: Theme.surface
                        border.width: 1
                        border.color: Theme.border
                        RowLayout {
                            anchors.centerIn: parent
                            spacing: Theme.pad
                            Text {
                                textFormat: Text.PlainText
                                text: root.status.code || ""
                                color: Theme.text
                                font.pixelSize: Theme.fontHero
                                font.weight: Font.DemiBold
                                font.letterSpacing: 4
                                font.family: Theme.mono
                            }
                            AppButton {
                                iconName: root.copied ? "check" : "copy"
                                text: root.copied ? "Copiado" : "Copiar código"
                                onClicked: {
                                    root.channel.copy((root.status.code || "").replace("-", ""))
                                    root.copied = true
                                    copiedTimer.restart()
                                }
                            }
                        }
                    }
                    StepLine {
                        number: 1
                        text: qsTr("No WhatsApp, abra Dispositivos conectados e toque em Conectar dispositivo")
                    }
                    StepLine {
                        number: 2
                        text: qsTr("Toque em Conectar com número de telefone")
                    }
                    StepLine {
                        number: 3
                        text: qsTr("Digite este código no celular")
                    }
                    RowLayout {
                        spacing: Theme.gap
                        TypingDots {
                            visible: root.waiting
                            running: visible
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: root.problem !== "" ? root.problem : "Aguardando o celular."
                            color: root.problem !== "" ? Theme.danger : Theme.faint
                            font.pixelSize: Theme.fontSmall
                        }
                    }
                }
            }
        }

        // Telegram: vincular um chat ao bot (DEC-241).
        TelegramChatLinkSteps {
            id: chatSteps
            Layout.fillWidth: true
            visible: root.step === "chat"
            channel: root.channel
            number: root.chatNumber
            onSkipped: root.afterChat()
        }
        // Discord: adicionar o bot a um servidor pelo convite do OAuth2 (DEC-240).
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.step === "install"
            spacing: Theme.pad

            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("O bot está conectado. Para falar com ele, adicione-o a um servidor seu: o navegador abre a autorização do Discord, você escolhe o servidor e confirma.")
                color: Theme.secondary
                font.pixelSize: Theme.fontBody
                wrapMode: Text.Wrap
                lineHeight: 1.2
            }
            StepLine {
                number: 1
                text: qsTr("Clique em Adicionar ao servidor e escolha o servidor")
            }
            StepLine {
                number: 2
                text: qsTr("No Discord, mande uma mensagem direta ao bot ou mencione o bot num canal")
            }
            StepLine {
                number: 3
                text: qsTr("O bot responde com um código: aprove em Solicitações, aqui no zabot")
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("O convite pede só o que o bot usa: ver canais, enviar mensagens (também em tópicos), inserir links, anexar arquivos, ler o histórico e reagir. Nos canais, ele só responde quando alguém o menciona ou responde a ele, e só nos canais que você permitir.")
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.gap
                AppButton {
                    kind: "primary"
                    iconName: "external"
                    text: qsTr("Adicionar ao servidor")
                    enabled: root.installUrl !== ""
                    onClicked: Qt.openUrlExternally(root.installUrl)
                }
                AppButton {
                    kind: "ghost"
                    iconName: "external"
                    text: qsTr("Abrir no Discord")
                    onClicked: Qt.openUrlExternally("https://discord.com/channels/@me")
                }
                Item {
                    Layout.fillWidth: true
                }
                AppButton {
                    text: qsTr("Continuar")
                    onClicked: root.afterLink()
                }
            }
        }

        // Passo 2: o Orquestrador.
        ColumnLayout {
            Layout.fillWidth: true
            visible: root.step === "agent"
            spacing: Theme.pad

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: agentRow.implicitHeight + 28
                radius: Theme.radiusLarge
                color: Theme.surface
                border.width: 1
                border.color: Theme.border
                RowLayout {
                    id: agentRow
                    x: 14
                    y: 14
                    width: parent.width - 28
                    spacing: Theme.pad
                    Avatar {
                        size: 44
                        icon: "flabot"
                        color: root.discord ? Theme.discordBrand : root.telegram ? Theme.telegramBrand : Theme.whatsappBrand
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            textFormat: Text.PlainText
                            text: "Orquestrador do " + root.channel.name
                            color: Theme.text
                            font.pixelSize: Theme.fontChat
                            font.weight: Font.DemiBold
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: qsTr("Responde às mensagens de todos os seus números. Ele mesmo responde às curtas e passa o restante ao agente certo da sua equipe.")
                            color: Theme.muted
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 54
                radius: Theme.radius
                color: "transparent"
                border.width: 1
                border.color: Theme.borderStrong
                Text {
                    textFormat: Text.PlainText
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Modelo")
                    color: Theme.text
                    font.pixelSize: Theme.fontChat
                    font.weight: Font.Medium
                }
                ModelButton {
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    agent: root.agent
                    model: root.model
                    effort: root.effort
                    onPicked: (agent, model, effort) => {
                        root.agent = agent
                        root.model = model
                        root.effort = effort
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: root.problem !== ""
                text: root.problem
                color: Theme.danger
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Um modelo rápido deixa as respostas no celular mais ágeis; o trabalho pesado vai aos colegas.")
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.gap
                Item {
                    Layout.fillWidth: true
                }
                AppButton {
                    kind: "ghost"
                    text: qsTr("Agora não")
                    onClicked: root.close()
                }
                AppButton {
                    kind: "primary"
                    text: root.busy ? "Adicionando…" : "Adicionar"
                    enabled: !root.busy && root.agent !== ""
                    onClicked: {
                        root.busy = true
                        root.error = ""
                        root.channel.setOrchestrator(root.agent, root.model, root.effort, "")
                    }
                }
            }
        }
    }
}
