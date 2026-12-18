import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// O WhatsApp na loja (DEC-97): os números vinculados, os ajustes de cada um, o Orquestrador,
// quem pode escrever, as solicitações de quem recebeu um código, informações e desconectar.
Flickable {
    id: root
    /// O canal (DEC-101, DEC-240): `WhatsApp`, `Telegram` ou `Discord`.
    property var channel: WhatsApp
    readonly property bool telegram: channel.platform === "telegram"
    readonly property bool discord: channel.platform === "discord"
    /// A conta é um bot (Telegram, Discord): vinculado pelo token e sempre dedicado.
    readonly property bool botAccount: channel.dedicatedOnly
    /// A cor da plataforma (a mesma do Orquestrador dela).
    readonly property color brand: discord ? Theme.discordBrand : telegram ? Theme.telegramBrand : Theme.whatsappBrand
    /// Como a tela chama uma conta: um bot no Telegram e no Discord, um número no WhatsApp.
    readonly property string account: botAccount ? "bot" : "número"
    /// Abre a vinculação assim que a página aparece (o "Conectar" da lista).
    property bool connectNow: false
    property string chosen: ""
    signal back()
    signal openBot(string id)

    contentWidth: width
    contentHeight: column.implicitHeight + 64
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    readonly property var numbers: {
        root.channel.revision
        return root.channel.numbers()
    }
    readonly property var number: numbers.find(n => n.id === chosen) || numbers[0] || null
    readonly property string numberName: number ? (number.name !== "" ? number.name + " (" + number.masked + ")" : number.masked) : ""
    readonly property string orchestratorId: {
        root.channel.revision
        return root.channel.orchestrator()
    }
    readonly property var orchestrator: {
        Bots.revision
        return orchestratorId !== "" ? Bots.bot(orchestratorId) : ({})
    }
    readonly property var states: ({
        online: { text: qsTr("Conectado"), tone: "good" },
        connecting: { text: qsTr("Conectando…"), tone: "neutral" },
        paused: { text: qsTr("Pausado"), tone: "neutral" },
        logged_out: { text: qsTr("Desvinculado"), tone: "warn" },
        failing: { text: qsTr("Com falha"), tone: "bad" }
    })
    readonly property var overall: numbers.length === 0 ? { text: qsTr("Não conectado"), tone: "neutral" }
        : states[numbers[0].state] || states.connecting

    Component.onCompleted: {
        if (connectNow && root.channel.available)
            Qt.callLater(linkDialog.begin)
    }

    component Panel: Rectangle {
        default property alias content: inner.data
        Layout.fillWidth: true
        implicitHeight: inner.implicitHeight + 32
        radius: Theme.radius
        color: Theme.surface
        border.width: 1
        border.color: Theme.border
        ColumnLayout {
            id: inner
            x: 16
            y: 16
            width: parent.width - 32
            spacing: Theme.gap
        }
    }
    component Heading: Text {
        Layout.topMargin: Theme.pad
        color: Theme.text
        font.pixelSize: Theme.fontTitle
        font.weight: Font.DemiBold
    }
    component Note: Text {
        Layout.fillWidth: true
        color: Theme.muted
        font.pixelSize: Theme.fontBody
        wrapMode: Text.Wrap
        lineHeight: 1.2
    }
    component Toggle: RowLayout {
        id: toggle
        property string title
        property string detail
        property bool checked
        signal toggled(bool on)
        Layout.fillWidth: true
        spacing: Theme.pad
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                textFormat: Text.PlainText
                text: toggle.title
                color: Theme.text
                font.pixelSize: Theme.fontChat
                font.weight: Font.Medium
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: toggle.detail
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
            }
        }
        Switch {
            checked: toggle.checked
            Accessible.name: toggle.title
            onToggled: toggle.toggled(checked)
        }
    }

    ColumnLayout {
        id: column
        x: Math.max(32, (root.width - width) / 2)
        y: 24
        width: Math.min(860, root.width - 64)
        spacing: Theme.pad

        AppButton {
            kind: "ghost"
            iconName: "back"
            text: qsTr("Apps")
            onClicked: root.back()
        }

        // Cabeçalho.
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.padLarge
            AppLogo {
                icon: root.channel.platform
                size: 64
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                RowLayout {
                    spacing: Theme.pad
                    Text {
                        textFormat: Text.PlainText
                        text: root.channel.name
                        color: Theme.text
                        font.pixelSize: Theme.fontHeading + 6
                        font.weight: Font.DemiBold
                    }
                    Chip {
                        text: root.overall.text
                        tone: root.overall.tone
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: root.discord ? "Conecte um bot seu do Discord ao zabot. Ele responde em mensagem direta e nos canais de servidor que você permitir, quando alguém o menciona; o Orquestrador do Discord consulta o agente certo, e só quem você aprovar fala com ele."
                        : root.telegram ? "Conecte um bot do Telegram ao zabot. O Orquestrador do Telegram consulta o agente certo e responde; só quem você aprovar fala com ele."
                                        : "Vincule um número do WhatsApp a este computador. O Orquestrador do WhatsApp consulta o agente certo e responde."
                    color: Theme.muted
                    font.pixelSize: Theme.fontChat
                    wrapMode: Text.Wrap
                }
            }
            AppButton {
                kind: root.numbers.length === 0 ? "primary" : "secondary"
                iconName: "plus"
                text: root.botAccount ? "Conectar um bot" : "Vincular um número"
                enabled: root.channel.available
                onClicked: linkDialog.begin()
            }
        }
        Panel {
            visible: !root.channel.available
            border.color: Theme.warning
            Note {
                text: "O programa do " + root.channel.name + " (zabot-" + root.channel.platform + ") não veio com este zabot. Instale a versão completa para conectar."
            }
        }

        // Números.
        Heading {
            text: qsTr("Números")
        }
        Panel {
            Note {
                visible: root.numbers.length === 0
                text: root.discord ? "Nenhum bot conectado. Crie um aplicativo no Developer Portal do Discord e cole o token do bot aqui."
                    : root.telegram ? "Nenhum bot conectado. Crie um bot no @BotFather e cole o token aqui."
                                    : "Nenhum número vinculado. Vincule o seu número ou um número só para o zabot."
            }
            Repeater {
                model: root.numbers
                ColumnLayout {
                    id: line
                    required property var modelData
                    required property int index
                    readonly property var state: root.states[modelData.state] || root.states.connecting
                    readonly property bool selected: root.number !== null && root.number.id === modelData.id
                    Layout.fillWidth: true
                    spacing: 6
                    Rectangle {
                        Layout.fillWidth: true
                        visible: line.index > 0
                        implicitHeight: 1
                        color: Theme.border
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.pad
                        AbstractButton {
                            Layout.fillWidth: true
                            implicitHeight: 44
                            hoverEnabled: true
                            enabled: root.numbers.length > 1
                            onClicked: root.chosen = line.modelData.id
                            background: Rectangle {
                                radius: Theme.radius
                                color: line.selected && root.numbers.length > 1 ? Theme.raised : "transparent"
                            }
                            contentItem: RowLayout {
                                spacing: Theme.gap
                                Rectangle {
                                    Layout.leftMargin: 4
                                    implicitWidth: 36
                                    implicitHeight: 36
                                    radius: 18
                                    color: Theme.hover
                                    Image {
                                        anchors.centerIn: parent
                                        width: 18
                                        height: 18
                                        sourceSize: Qt.size(36, 36)
                                        source: Theme.icon("logo-" + root.channel.platform, root.brand)
                                    }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 0
                                    Text {
                                        Layout.fillWidth: true
                                        text: line.modelData.name !== "" ? line.modelData.name : line.modelData.masked
                                        textFormat: Text.PlainText
                                        color: Theme.text
                                        font.pixelSize: Theme.fontChat
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        textFormat: Text.PlainText
                                        text: line.modelData.masked + " · " + (root.discord ? "Bot do Discord" : line.modelData.personal ? "Número pessoal" : "Número do zabot")
                                        color: Theme.faint
                                        font.pixelSize: Theme.fontSmall
                                    }
                                }
                                Chip {
                                    text: line.state.text
                                    tone: line.state.tone
                                }
                            }
                        }
                        AppButton {
                            visible: line.modelData.state === "online" || line.modelData.state === "paused"
                            implicitHeight: 32
                            text: line.modelData.state === "paused" ? "Retomar" : "Pausar"
                            onClicked: root.channel.pause(line.modelData.id, line.modelData.state !== "paused")
                        }
                        AppButton {
                            visible: line.modelData.state === "failing"
                            implicitHeight: 32
                            iconName: "refresh"
                            text: qsTr("Reconectar")
                            onClicked: root.channel.reconnect(line.modelData.id)
                        }
                        AppButton {
                            visible: line.modelData.state === "logged_out"
                            implicitHeight: 32
                            text: qsTr("Vincular de novo")
                            onClicked: linkDialog.begin()
                        }
                        // Discord (DEC-240): o convite do OAuth2 põe o bot num servidor.
                        AppButton {
                            visible: root.discord && root.channel.installUrl(line.modelData.phone) !== ""
                            implicitHeight: 32
                            iconName: "external"
                            text: qsTr("Adicionar ao servidor")
                            onClicked: Qt.openUrlExternally(root.channel.installUrl(line.modelData.phone))
                        }
                        AppButton {
                            kind: "ghost"
                            implicitHeight: 32
                            text: qsTr("Desconectar")
                            onClicked: disconnectDialog.ask(line.modelData)
                        }
                    }
                    Note {
                        visible: text !== ""
                        font.pixelSize: Theme.fontSmall
                        color: line.modelData.state === "failing" ? Theme.danger : Theme.muted
                        text: line.modelData.detail !== "" ? line.modelData.detail
                            : root.telegram ? "Os chats que você vincular e as pessoas que você aprovar falam com o zabot."
                            : root.botAccount ? "Quem escreve para o bot pela primeira vez (você também) recebe um código para aprovar em Solicitações. Só quem você aprovar fala com os agentes."
                            : line.modelData.personal ? "Seu chat “Mensagem para você mesmo” e as pessoas que você permitir falam com o zabot."
                            : "Seu chat “Mensagem para você mesmo” e as pessoas que você permitir falam com o zabot. Outras pessoas recebem um código para passar a você."
                    }
                }
            }
        }

        // Ajustes do número escolhido.
        Panel {
            visible: root.number !== null
            Toggle {
                visible: !root.botAccount
                title: qsTr("Número pessoal")
                detail: qsTr("É o seu próprio número: o zabot só responde ao seu chat “Mensagem para você mesmo” e às pessoas permitidas, e ignora o resto.")
                checked: root.number ? root.number.personal : true
                onToggled: on => root.channel.setSetting(root.number.id, "personal", on)
            }
            Rectangle {
                visible: !root.botAccount
                Layout.fillWidth: true
                implicitHeight: 1
                color: Theme.border
            }
            Toggle {
                title: qsTr("Mensagem “Trabalhando nisso…”")
                detail: qsTr("Responde na hora e troca pela resposta quando o agente termina.")
                checked: root.number ? root.number.workingMessage : true
                onToggled: on => root.channel.setSetting(root.number.id, "workingMessage", on)
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: Theme.border
            }
            Toggle {
                title: qsTr("Reações de status")
                detail: qsTr("👀 ao receber, ✅ ao terminar, ❌ se falhar e 🫡 ao parar.")
                checked: root.number ? root.number.reactions : true
                onToggled: on => root.channel.setSetting(root.number.id, "reactions", on)
            }
        }

        // Orquestrador.
        Heading {
            text: qsTr("Orquestrador")
        }
        Panel {
            Note {
                text: "Este agente recebe as mensagens do " + root.channel.name + " de todas as contas conectadas. Ele mesmo responde às curtas, encaminha o restante do trabalho ao agente certo e responde no " + root.channel.name + "."
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                visible: root.orchestratorId !== ""
                spacing: Theme.pad
                Avatar {
                    size: 40
                    icon: root.orchestrator.icon || "flabot"
                    color: root.orchestrator.color || root.brand
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Text {
                        textFormat: Text.PlainText
                        text: root.orchestrator.name || "Agente excluído"
                        color: Theme.text
                        font.pixelSize: Theme.fontChat
                        font.weight: Font.Medium
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: root.orchestrator.title || ""
                        color: Theme.faint
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideRight
                    }
                }
                AppButton {
                    text: qsTr("Abrir conversa")
                    iconName: "chat"
                    onClicked: root.openBot(root.orchestratorId)
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 6
                visible: root.orchestratorId === ""
                spacing: Theme.pad
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("Nenhum agente responde ainda")
                    color: Theme.secondary
                    font.pixelSize: Theme.fontChat
                }
                AppButton {
                    kind: "primary"
                    iconName: "plus"
                    text: qsTr("Adicionar agente")
                    enabled: root.numbers.length > 0
                    onClicked: linkDialog.startAt("agent")
                }
            }
        }

        // Quem pode escrever.
        Heading {
            visible: root.number !== null
            text: "Quem pode escrever para " + root.numberName
        }
        Panel {
            visible: root.number !== null
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.gap
                Note {
                    text: root.discord ? qsTr("Estas pessoas e canais podem passar trabalho para seus agentes.")
                                       : qsTr("Estes contatos e grupos podem passar trabalho para seus agentes.")
                }
                AppButton {
                    visible: root.telegram
                    implicitHeight: 32
                    kind: "primary"
                    iconName: "chat"
                    text: qsTr("Vincular um chat")
                    enabled: root.number !== null && root.number.state === "online"
                    onClicked: linkDialog.startAt("chat", root.number.id)
                }
                AppButton {
                    implicitHeight: 32
                    iconName: "plus"
                    text: qsTr("Adicionar contato")
                    enabled: root.number !== null && root.number.state === "online"
                    onClicked: allowDialog.begin("contact")
                }
                AppButton {
                    implicitHeight: 32
                    iconName: "plus"
                    text: root.discord ? qsTr("Adicionar canal") : qsTr("Adicionar grupo")
                    enabled: root.number !== null && root.number.state === "online"
                    onClicked: allowDialog.begin("group")
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.topMargin: 6
                visible: root.number !== null && root.number.allowed.length === 0
                text: root.telegram ? qsTr("Ninguém pode escrever ainda. Toque em Vincular um chat e abra a conversa com o bot.")
                                    : root.discord ? qsTr("Ninguém aprovado ainda. Aprove quem mandar o código ou adicione um canal de servidor.")
                                   : qsTr("Só você pode escrever. Adicione um contato ou um grupo.")
                color: Theme.faint
                font.pixelSize: Theme.fontBody
            }
            Repeater {
                model: root.number ? root.number.allowed : []
                RowLayout {
                    id: person
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    spacing: Theme.gap
                    Rectangle {
                        implicitWidth: 32
                        implicitHeight: 32
                        radius: 16
                        color: Theme.hover
                        Text {
                            textFormat: Text.PlainText
                            anchors.centerIn: parent
                            visible: !person.modelData.group
                            text: (person.modelData.name || "?").charAt(0).toUpperCase()
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.DemiBold
                        }
                        Icon {
                            anchors.centerIn: parent
                            visible: person.modelData.group
                            name: "chat"
                            size: 16
                            color: Theme.secondary
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Text {
                            Layout.fillWidth: true
                            text: person.modelData.name
                            textFormat: Text.PlainText
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                            elide: Text.ElideRight
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: person.modelData.group ? (root.discord ? "Canal · responde quando mencionado" : "Grupo · responde quando mencionado") : person.modelData.masked
                            color: Theme.faint
                            font.pixelSize: Theme.fontSmall
                        }
                    }
                    AppComboBox {
                        visible: !person.modelData.group
                        implicitWidth: 180
                        items: [{ id: "tasks", name: "Pode dar tarefas" }, { id: "read", name: "Somente leitura" }]
                        current: person.modelData.readOnly ? "read" : "tasks"
                        onPicked: id => root.channel.setReadOnly(root.number.id, person.modelData.id, id === "read")
                    }
                    IconButton {
                        iconName: "trash"
                        tip: qsTr("Remover")
                        onClicked: root.channel.removeAllowed(root.number.id, person.modelData.id)
                    }
                }
            }
        }

        // Solicitações (número dedicado).
        Heading {
            visible: root.number !== null && !root.number.personal
            text: "Solicitações para " + root.numberName
        }
        Panel {
            visible: root.number !== null && !root.number.personal
            Note {
                text: "Estas pessoas escreveram para o " + root.account + " e receberam um código. Aprove uma pessoa só quando ela passar a você o mesmo código." + (root.telegram ? " Para a sua própria conversa ou um grupo seu, use Vincular um chat." : "")
            }
            Text {
                textFormat: Text.PlainText
                Layout.topMargin: 6
                visible: root.number !== null && root.number.pairings.length === 0
                text: qsTr("Nenhuma solicitação.")
                color: Theme.faint
                font.pixelSize: Theme.fontBody
            }
            Repeater {
                model: root.number ? root.number.pairings : []
                RowLayout {
                    id: request
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    spacing: Theme.gap
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Text {
                            textFormat: Text.PlainText
                            text: "Código " + request.modelData.code + " · " + request.modelData.masked
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                            font.family: Theme.mono
                        }
                        Text {
                            visible: request.modelData.name !== ""
                            text: request.modelData.name
                            textFormat: Text.PlainText
                            color: Theme.faint
                            font.pixelSize: Theme.fontSmall
                        }
                    }
                    AppButton {
                        implicitHeight: 30
                        kind: "primary"
                        text: qsTr("Aprovar")
                        onClicked: root.channel.approve(root.number.id, request.modelData.code)
                    }
                    AppButton {
                        implicitHeight: 30
                        kind: "ghost"
                        text: qsTr("Recusar")
                        onClicked: root.channel.decline(root.number.id, request.modelData.code)
                    }
                }
            }
        }

        // Informações.
        Heading {
            visible: root.number !== null
            text: qsTr("Informações")
        }
        Panel {
            visible: root.number !== null
            Repeater {
                model: root.number ? [
                    { label: qsTr("Número"), value: root.number.phone },
                    { label: qsTr("Vinculado em"), value: root.number.linkedAt },
                    { label: qsTr("Aparelho no celular"), value: "zabot (Chrome)" },
                    { label: qsTr("Como funciona"), value: root.discord ? "O zabot recebe as mensagens do bot pelo Gateway do Discord, direto deste computador. As mensagens não passam por servidores do zabot." : root.telegram ? "O zabot recebe as mensagens do bot pela Bot API do Telegram, direto deste computador. As mensagens não passam por servidores do zabot." : "Este computador aparece em Dispositivos conectados, como o WhatsApp Web. As mensagens não passam por servidores do zabot." }
                ] : []
                RowLayout {
                    id: fact
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: Theme.pad
                    Text {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 180
                        Layout.alignment: Qt.AlignTop
                        text: fact.modelData.label
                        color: Theme.muted
                        font.pixelSize: Theme.fontBody
                    }
                    Text {
                        Layout.fillWidth: true
                        text: fact.modelData.value
                        textFormat: Text.PlainText
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                        wrapMode: Text.Wrap
                    }
                }
            }
        }

        // Zona de perigo.
        Heading {
            visible: root.number !== null
            text: qsTr("Zona de perigo")
            color: Theme.danger
        }
        Panel {
            visible: root.number !== null
            border.color: Theme.danger
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.pad
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        textFormat: Text.PlainText
                        text: "Desconectar " + root.numberName
                        color: Theme.text
                        font.pixelSize: Theme.fontChat
                        font.weight: Font.Medium
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: root.botAccount ? "Desliga o bot do zabot e apaga o token guardado e os arquivos recebidos. Com o último bot, o Orquestrador e as conversas dele também saem."
                                            : "Remove este computador dos dispositivos conectados e apaga a sessão e os arquivos recebidos. Com o último número, o Orquestrador e as conversas dele também saem."
                        color: Theme.muted
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.Wrap
                    }
                }
                AppButton {
                    kind: "danger"
                    text: qsTr("Desconectar")
                    onClicked: disconnectDialog.ask(root.number)
                }
            }
        }
    }

    WhatsAppLinkDialog {
        channel: root.channel
        id: linkDialog
        onOpenBot: id => root.openBot(id)
    }
    WhatsAppAllowDialog {
        channel: root.channel
        id: allowDialog
        number: root.number ? root.number.id : ""
        numberName: root.numberName
        allowed: root.number ? root.number.allowed : []
    }
    ConfirmDialog {
        id: disconnectDialog
        heading: "Desconectar " + (payload ? (payload.name !== "" ? payload.name : payload.masked) : "") + "?"
        message: root.botAccount ? "O zabot desliga este bot e apaga o token guardado e os arquivos recebidos. As conversas continuam no zabot, a não ser que este seja o último bot."
                               : "O zabot sai dos dispositivos conectados deste número e apaga a sessão e os arquivos recebidos. As conversas continuam no zabot, a não ser que este seja o último número."
        confirmText: qsTr("Desconectar")
        cancelText: qsTr("Manter vinculado")
        destructive: true
        onConfirmed: data => root.channel.disconnect(data.id)
    }
}
