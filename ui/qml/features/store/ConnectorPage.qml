import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Um conector: o que ele faz, exemplos de pedido, a conexão (login pelo navegador, token ou
// nada), quanto ele pode fazer, as ferramentas anunciadas, quais agentes o usam e as informações
// de quem o publica. Tudo vem do manifesto (`Connectors.connector`); nada aqui é próprio de um
// serviço.
Flickable {
    id: root
    property string connectorId: ""
    /// Abre a conexão assim que a página aparece (o "Conectar" da lista).
    property bool connectNow: false
    signal back()
    /// Um exemplo de pedido foi escolhido: vira o rascunho de uma conversa.
    signal tryPrompt(string text)

    contentWidth: width
    contentHeight: column.implicitHeight + 64
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    readonly property var info: {
        Connectors.revision
        Bots.revision
        return Connectors.connector(connectorId)
    }
    readonly property bool connected: info.connected === true
    readonly property string phase: info.phase || "available"
    readonly property string auth: info.auth || "token"
    readonly property bool mustConnect: !connected || phase === "needs_auth"
    readonly property var status: phases[phase] || phases.available
    property bool copied: false

    readonly property var phases: ({
        available: { text: qsTr("Não conectado"), tone: "neutral" },
        needs_auth: { text: qsTr("Precisa conectar de novo"), tone: "warn" },
        paused: { text: qsTr("Desligado"), tone: "neutral" },
        starting: { text: qsTr("Iniciando…"), tone: "neutral" },
        ready: { text: qsTr("Conectado"), tone: "good" },
        failing: { text: qsTr("Com falha"), tone: "bad" }
    })
    readonly property var modes: ({
        allow: { text: qsTr("Sem perguntar"), tone: "good" },
        ask: { text: qsTr("Pergunta antes"), tone: "neutral" },
        ask_always: { text: qsTr("Pergunta sempre"), tone: "warn" },
        deny: { text: qsTr("Bloqueada"), tone: "bad" }
    })
    readonly property var ways: ({
        oauth: "Login pelo navegador: você entra na sua conta e autoriza o zabot. Nenhuma chave é copiada.",
        token: "Com um token de acesso que você cria no serviço e cola aqui.",
        none: "Sem login: o zabot fala direto com o servidor."
    })
    readonly property var facts: [
        { label: qsTr("Desenvolvedor"), value: info.publisher || "", link: "" },
        { label: qsTr("Categoria"), value: info.category || "", link: "" },
        { label: qsTr("Versão"), value: info.version ? String(info.version) : "", link: "" },
        { label: qsTr("Servidor"), value: info.url || info.package || "", link: "" },
        { label: qsTr("Comando"), value: info.command || "", link: "" },
        { label: qsTr("Site"), value: info.homepage || "", link: info.homepage || "" },
        { label: qsTr("Política de privacidade"), value: info.privacyUrl || "", link: info.privacyUrl || "" },
        { label: qsTr("Termos de serviço"), value: info.termsUrl || "", link: info.termsUrl || "" }
    ].filter(row => row.value !== "")

    function connect() {
        if (!Connectors.available)
            return
        if (auth === "none") {
            Connectors.connectTo(connectorId, ({}), "read")
            return
        }
        dialog.access = info.access === "write" ? "write" : "read"
        dialog.begin()
    }
    function tint(color, alpha) {
        return Qt.rgba(color.r, color.g, color.b, alpha)
    }

    Component.onCompleted: {
        if (connectNow && mustConnect)
            Qt.callLater(connect)
    }

    Connections {
        target: Connectors
        function onCustomRemoved(id) {
            if (id === root.connectorId)
                root.back()
        }
    }
    Timer {
        id: copiedTimer
        interval: 1600
        onTriggered: root.copied = false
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
                icon: root.info.icon || ""
                size: 64
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                RowLayout {
                    spacing: Theme.pad
                    Text {
                        text: root.info.name || ""
                        textFormat: Text.PlainText
                        color: Theme.text
                        font.pixelSize: Theme.fontHeading + 6
                        font.weight: Font.DemiBold
                    }
                    Chip {
                        text: root.status.text
                        tone: root.status.tone
                    }
                }
                Text {
                    Layout.fillWidth: true
                    text: root.info.tagline || ""
                    textFormat: Text.PlainText
                    color: Theme.muted
                    font.pixelSize: Theme.fontChat
                    wrapMode: Text.Wrap
                }
            }
            AppButton {
                visible: (root.info.homepage || "") !== ""
                iconName: root.copied ? "check" : "copy"
                text: root.copied ? "Link copiado" : "Copiar link"
                onClicked: {
                    Connectors.copy(root.info.homepage)
                    root.copied = true
                    copiedTimer.restart()
                }
            }
            AppButton {
                visible: root.mustConnect
                kind: "primary"
                iconName: "plus"
                text: root.phase === "needs_auth" ? "Conectar de novo" : "Conectar"
                enabled: Connectors.available
                onClicked: root.connect()
            }
            Switch {
                visible: !root.mustConnect
                checked: root.info.enabled === true
                Accessible.name: qsTr("Conector ligado")
                onToggled: Connectors.setEnabled(root.connectorId, checked)
            }
        }

        // Exemplos de pedido.
        Rectangle {
            Layout.fillWidth: true
            Layout.topMargin: Theme.gap
            visible: (root.info.prompts || []).length > 0
            implicitHeight: hero.implicitHeight + 48
            radius: Theme.radiusLarge
            border.width: 1
            border.color: Theme.border
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop {
                    position: 0
                    color: Qt.tint(Theme.surface, root.tint(Theme.accent, 0.34))
                }
                GradientStop {
                    position: 1
                    color: Qt.tint(Theme.surface, root.tint(Theme.accent, 0.06))
                }
            }
            ColumnLayout {
                id: hero
                x: 24
                y: 24
                width: Math.min(parent.width - 48, 620)
                spacing: Theme.gap
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    Layout.bottomMargin: Theme.gap
                    text: qsTr("Experimente pedir a um agente")
                    color: Theme.text
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                }
                Repeater {
                    model: root.info.prompts || []
                    AbstractButton {
                        id: prompt
                        required property string modelData
                        Layout.fillWidth: true
                        implicitHeight: Math.max(48, promptText.implicitHeight + 24)
                        hoverEnabled: true
                        Accessible.name: modelData
                        onClicked: root.tryPrompt(modelData)
                        background: Rectangle {
                            radius: Theme.radius
                            color: prompt.hovered ? Theme.raised : Theme.bg
                            border.width: 1
                            border.color: prompt.hovered ? Theme.borderStrong : Theme.border
                        }
                        contentItem: RowLayout {
                            spacing: Theme.pad
                            Text {
                                id: promptText
                                Layout.fillWidth: true
                                Layout.leftMargin: 14
                                text: prompt.modelData
                                textFormat: Text.PlainText
                                color: Theme.secondary
                                font.pixelSize: Theme.fontBody
                                wrapMode: Text.Wrap
                            }
                            Rectangle {
                                Layout.rightMargin: 10
                                implicitWidth: 28
                                implicitHeight: 28
                                radius: 14
                                color: prompt.hovered ? Theme.primary : Theme.hover
                                Icon {
                                    anchors.centerIn: parent
                                    name: "arrow-up"
                                    size: 16
                                    color: prompt.hovered ? Theme.primaryText : Theme.secondary
                                }
                            }
                        }
                    }
                }
            }
        }

        // Falha do servidor.
        Panel {
            visible: root.phase === "failing"
            border.color: Theme.danger
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: "O servidor do conector não está respondendo. O zabot tenta de novo sozinho, com espera crescente (" + (root.info.failures || 0) + " falhas seguidas)."
                color: Theme.text
                font.pixelSize: Theme.fontBody
                wrapMode: Text.Wrap
            }
            Text {
                Layout.fillWidth: true
                visible: text !== ""
                text: root.info.error || ""
                textFormat: Text.PlainText
                color: Theme.muted
                font.family: Theme.mono
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 4
                elide: Text.ElideRight
            }
        }

        // Conexão.
        Heading {
            text: qsTr("Conexão")
        }
        Panel {
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.pad
                Icon {
                    Layout.alignment: Qt.AlignTop
                    name: root.auth === "oauth" ? "globe" : root.auth === "token" ? "shield" : "plug"
                    size: 18
                    color: Theme.secondary
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: root.phase === "needs_auth" ? "A autorização venceu ou foi retirada. Conecte de novo para os agentes voltarem a usar."
                            : root.connected ? "Conectado. " + (root.ways[root.auth] || "")
                            : (root.ways[root.auth] || "")
                        color: root.phase === "needs_auth" ? Theme.warning : Theme.secondary
                        font.pixelSize: Theme.fontBody
                        wrapMode: Text.Wrap
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: Connectors.durable ? "A credencial fica no chaveiro do sistema e nunca é mostrada aos agentes."
                                                 : "Sem chaveiro do sistema: a credencial vale só até fechar o zabot."
                        visible: root.auth !== "none"
                        color: Connectors.durable ? Theme.faint : Theme.warning
                        font.pixelSize: Theme.fontSmall
                        wrapMode: Text.Wrap
                    }
                }
                AppButton {
                    visible: root.mustConnect
                    text: root.phase === "needs_auth" ? "Conectar de novo" : "Conectar"
                    enabled: Connectors.available
                    onClicked: root.connect()
                }
                AppButton {
                    visible: root.connected
                    kind: "ghost"
                    text: qsTr("Desconectar")
                    onClicked: disconnectDialog.ask(null)
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: !Connectors.available
                text: qsTr("Os apps precisam do hub do zabot, que não subiu nesta sessão.")
                color: Theme.warning
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
            }
            AccessChoice {
                Layout.fillWidth: true
                Layout.topMargin: Theme.gap
                visible: root.connected && root.info.canWrite === true
                value: root.info.access || "read"
                onPicked: value => Connectors.setAccess(root.connectorId, value)
            }
        }

        // Agentes.
        Heading {
            visible: root.connected
            text: qsTr("Agentes que podem usar")
        }
        Panel {
            visible: root.connected
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: (root.info.agents || []).length === 0
                text: qsTr("Você ainda não tem agentes.")
                color: Theme.faint
                font.pixelSize: Theme.fontBody
            }
            Repeater {
                model: root.info.agents || []
                RowLayout {
                    id: agent
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: Theme.pad
                    Avatar {
                        size: 28
                        icon: agent.modelData.icon
                        color: agent.modelData.color
                    }
                    Text {
                        Layout.fillWidth: true
                        text: agent.modelData.name
                        textFormat: Text.PlainText
                        color: Theme.text
                        font.pixelSize: Theme.fontChat
                        elide: Text.ElideRight
                    }
                    Switch {
                        checked: agent.modelData.on
                        Accessible.name: agent.modelData.name
                        onToggled: Connectors.setAgent(root.connectorId, agent.modelData.id, checked)
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Vale a partir da próxima conversa ou execução de cada agente.")
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
            }
        }

        // Ferramentas.
        Heading {
            visible: root.connected && (root.info.tools || []).length > 0
            text: qsTr("Ferramentas")
        }
        Panel {
            visible: root.connected && (root.info.tools || []).length > 0
            RowLayout {
                Layout.fillWidth: true
                visible: (root.info.pending || 0) > 0
                spacing: Theme.pad
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: root.info.pending === 1
                        ? "1 ferramenta espera a sua aprovação. Até lá, os agentes não a recebem."
                        : root.info.pending + " ferramentas esperam a sua aprovação. Até lá, os agentes não as recebem."
                    color: Theme.warning
                    font.pixelSize: Theme.fontBody
                    wrapMode: Text.Wrap
                }
                AppButton {
                    kind: "primary"
                    text: qsTr("Aprovar")
                    onClicked: Connectors.approvePending(root.connectorId)
                }
            }
            Repeater {
                model: root.info.tools || []
                RowLayout {
                    id: tool
                    required property var modelData
                    readonly property var mode: root.modes[modelData.offered ? modelData.mode : "deny"]
                    Layout.fillWidth: true
                    spacing: Theme.pad
                    opacity: modelData.offered ? 1 : 0.55
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1
                        Text {
                            Layout.fillWidth: true
                            text: tool.modelData.title || tool.modelData.name
                            textFormat: Text.PlainText
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: tool.modelData.name
                            textFormat: Text.PlainText
                            color: Theme.faint
                            font.family: Theme.mono
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                    Chip {
                        visible: tool.modelData.offered && !tool.modelData.approved
                        text: tool.modelData.changed ? "Mudou" : "A aprovar"
                        tone: "warn"
                    }
                    Chip {
                        text: !tool.modelData.offered && tool.modelData.mode !== "deny" ? "Fora do acesso" : tool.mode.text
                        tone: tool.modelData.offered ? tool.mode.tone : "neutral"
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: (root.info.unlisted || 0) > 0
                text: "O servidor anuncia mais " + root.info.unlisted + " ferramentas que este conector não oferece."
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
            }
        }

        // Informações.
        Heading {
            text: qsTr("Informações")
        }
        Text {
            Layout.fillWidth: true
            visible: text !== ""
            text: root.info.description || ""
            textFormat: Text.PlainText
            color: Theme.secondary
            font.pixelSize: Theme.fontChat
            lineHeight: 1.3
            wrapMode: Text.Wrap
        }
        Panel {
            visible: root.facts.length > 0
            Repeater {
                model: root.facts
                RowLayout {
                    id: fact
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    spacing: Theme.pad
                    Text {
                        textFormat: Text.PlainText
                        Layout.preferredWidth: 180
                        text: fact.modelData.label
                        color: Theme.muted
                        font.pixelSize: Theme.fontBody
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: fact.modelData.link === ""
                        text: fact.modelData.value
                        textFormat: Text.PlainText
                        color: Theme.secondary
                        font.pixelSize: Theme.fontBody
                        wrapMode: Text.WrapAnywhere
                    }
                    AbstractButton {
                        id: link
                        Layout.fillWidth: true
                        visible: fact.modelData.link !== ""
                        hoverEnabled: true
                        Accessible.name: fact.modelData.label
                        onClicked: Connectors.open(fact.modelData.link)
                        contentItem: RowLayout {
                            spacing: 6
                            Text {
                                Layout.maximumWidth: link.width - 24
                                text: fact.modelData.value
                                textFormat: Text.PlainText
                                color: Theme.accent
                                font.pixelSize: Theme.fontBody
                                font.underline: link.hovered
                                elide: Text.ElideMiddle
                            }
                            Icon {
                                name: "external"
                                size: 14
                                color: Theme.accent
                            }
                            Item {
                                Layout.fillWidth: true
                            }
                        }
                    }
                }
            }
        }
        Repeater {
            model: root.info.notes || []
            Text {
                required property string modelData
                Layout.fillWidth: true
                text: "•  " + modelData
                textFormat: Text.PlainText
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.pad
            visible: root.info.custom === true
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Este app foi adicionado por você. Removê-lo apaga a conexão e a definição dele.")
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.Wrap
            }
            AppButton {
                kind: "danger"
                iconName: "trash"
                text: qsTr("Remover app")
                onClicked: removeDialog.ask(null)
            }
        }
    }

    ConnectDialog {
        id: dialog
        connectorId: root.connectorId
        info: root.info
    }
    ConfirmDialog {
        id: disconnectDialog
        heading: "Desconectar " + (root.info.name || "") + "?"
        message: qsTr("A credencial é apagada do chaveiro do sistema e os agentes deixam de ver as ferramentas. Para voltar, será preciso conectar de novo.")
        confirmText: qsTr("Desconectar")
        onConfirmed: Connectors.disconnectFrom(root.connectorId)
    }
    ConfirmDialog {
        id: removeDialog
        heading: "Remover " + (root.info.name || "") + "?"
        message: qsTr("A conexão, a credencial e a definição deste app são apagadas. Os agentes deixam de ver as ferramentas dele.")
        confirmText: qsTr("Remover")
        destructive: true
        onConfirmed: Connectors.removeCustom(root.connectorId)
    }
}
