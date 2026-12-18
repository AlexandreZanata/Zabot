import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// A loja: apps (conectores), modelos de agente e habilidades, com a navegação à esquerda e os
// apps já conectados logo abaixo. O que aparece vem do catálogo (`Connectors`, `Store`) e da
// biblioteca do dono (`Knowledge`); nada é fixo na tela.
Item {
    id: root
    property string tab: Ui.value("store.tab", "apps")
    onTabChanged: Ui.setValue("store.tab", tab)
    property string adding: ""
    property int ticket: 0
    /// Conector aberto na página de detalhe; vazio mostra a loja.
    property string connectorId: ""
    /// O conector foi aberto pelo "Conectar" da lista: a conexão começa em seguida.
    property bool connectNow: false
    /// Categoria aberta por inteiro ("Ver tudo"); vazia mostra todas, resumidas.
    property string category: ""
    signal openBot(string id)
    /// Um exemplo de pedido de um app: vira rascunho de conversa.
    signal tryPrompt(string text)

    /// Quantos apps de cada categoria aparecem antes do "Ver tudo".
    readonly property int preview: 6
    readonly property var sections: [
        { key: "apps", title: qsTr("Apps"), icon: "plug", subtitle: qsTr("Conecte os serviços que você usa para os seus agentes trabalharem neles.") },
        { key: "agents", title: qsTr("Agentes"), icon: "bot", subtitle: qsTr("Agentes prontos para adicionar e adaptar.") },
        { key: "skills", title: qsTr("Habilidades"), icon: "book", subtitle: qsTr("Instruções reutilizáveis que você liga em cada agente.") }
    ]
    readonly property var section: sections.find(s => s.key === tab) || sections[0]

    /// Os canais de conversa (WhatsApp, DEC-97; Telegram, DEC-101; Discord, DEC-240) entram na
    /// lista como apps, com página própria. `id` e `name` trocam os da plataforma: o canal do
    /// Discord não pode ter o mesmo ID do conector do Discord, que segue na loja.
    function channelApp(channel, tagline, words, id, name) {
        if (!channel.present)
            return null
        const numbers = channel.numbers()
        const first = numbers.length > 0 ? numbers[0].state : ""
        return {
            id: id || channel.platform,
            name: name || channel.name,
            tagline: tagline,
            description: words,
            icon: channel.platform,
            category: "Comunicação",
            connected: numbers.length > 0,
            phase: first === "online" ? "ready" : first === "failing" ? "failing" : first === "logged_out" ? "needs_auth"
                 : first === "paused" ? "paused" : "starting",
            pending: numbers.reduce((sum, n) => sum + n.pairings.length, 0)
        }
    }
    function channelOf(id) {
        return id === "whatsapp" ? WhatsApp : id === "telegram" ? Telegram : id === root.discordChannelId ? Discord : null
    }
    /// O ID do canal do Discord na loja ("discord" é o do conector).
    readonly property string discordChannelId: "discord-canal"
    readonly property var whatsappApp: {
        WhatsApp.revision
        return channelApp(WhatsApp, "Converse com seus agentes pelo WhatsApp.", "WhatsApp mensagens celular Orquestrador")
    }
    readonly property var telegramApp: {
        Telegram.revision
        return channelApp(Telegram, "Converse com seus agentes por um bot do Telegram.", "Telegram bot mensagens celular Orquestrador")
    }
    readonly property var discordApp: {
        Discord.revision
        return channelApp(Discord, "Converse com seus agentes por um bot seu do Discord, nos servidores ou em mensagem direta.",
                          "Discord canal bot servidor mensagens Orquestrador", root.discordChannelId, "Discord (canal)")
    }
    readonly property var everyApp: {
        Connectors.revision
        return Connectors.all().concat([whatsappApp, telegramApp, discordApp].filter(app => app !== null))
    }
    readonly property var apps: everyApp.filter(matches)
    readonly property var mine: everyApp.filter(app => app.connected === true)
    /// Os apps em grupos por categoria, em ordem alfabética.
    readonly property var groups: {
        const byName = {}
        for (const app of apps) {
            const name = app.category || "Outros"
            if (byName[name] === undefined)
                byName[name] = []
            byName[name].push(app)
        }
        return Object.keys(byName).sort((a, b) => a.localeCompare(b)).map(name => ({ name: name, items: byName[name] }))
    }
    readonly property var appPhases: ({
        available: { text: "", tone: "neutral" },
        needs_auth: { text: qsTr("Reconectar"), tone: "warn" },
        paused: { text: qsTr("Desligado"), tone: "neutral" },
        starting: { text: qsTr("Iniciando…"), tone: "neutral" },
        ready: { text: qsTr("Conectado"), tone: "good" },
        failing: { text: qsTr("Com falha"), tone: "bad" }
    })

    readonly property string needle: search.text.trim().toLowerCase()
    function matches(item) {
        if (needle === "")
            return true
        return (item.name + " " + (item.summary || "") + " " + (item.description || "") + " " + (item.tagline || "") + " " + (item.category || ""))
            .toLowerCase().indexOf(needle) >= 0
    }
    readonly property var templates: Store.agents.filter(matches)
    readonly property var library: {
        Knowledge.revision
        return Knowledge.skills.filter(matches)
    }
    readonly property var offered: Store.skills.filter(s => !s.installed && matches(s))
    readonly property var bots: {
        Bots.revision
        return Bots.everyone()
    }

    function assign(botId, skillId, on) {
        const bot = Bots.bot(botId)
        const next = (bot.skills || []).filter(s => s !== skillId)
        if (on)
            next.push(skillId)
        // Só as habilidades: o resto da definição fica como o serviço tem (auditoria 3.6 item 12).
        Bots.patch(botId, { skills: next })
    }

    function editSkill(id) {
        editor.skillId = id
        editor.open()
    }
    function openConnector(id, connect) {
        connectNow = connect
        connectorId = id
    }
    function show(key) {
        connectorId = ""
        category = ""
        tab = key
    }

    Connections {
        target: Store
        function onAgentReady(form) {
            const choice = Bots.defaultChoice
            form.agent = choice.agent
            form.model = choice.model
            form.effort = choice.effort
            form.color = Avatars.nativeColor(form.icon)
            // As rotinas do modelo valem na hora do dono, não em UTC.
            form.timezone = Bots.systemZone()
            root.ticket = Bots.save(form, true)
        }
        function onFailed(message) {
            root.adding = ""
        }
    }
    Connections {
        target: Bots
        enabled: root.adding !== ""
        function onSaved(id, ticket) {
            if (ticket !== root.ticket)
                return
            root.adding = ""
            root.openBot(id)
        }
        function onFailed(message, ticket) {
            if (ticket !== root.ticket)
                return
            root.adding = ""
        }
    }

    component NavItem: AbstractButton {
        id: nav
        property string iconName
        property bool chosen: false
        Layout.fillWidth: true
        implicitHeight: 36
        hoverEnabled: true
        Accessible.name: text
        background: Rectangle {
            radius: Theme.radius
            color: nav.chosen ? Theme.raised : nav.hovered ? Theme.hover : "transparent"
        }
        contentItem: RowLayout {
            spacing: Theme.gap
            Icon {
                Layout.leftMargin: 10
                name: nav.iconName
                size: 18
                color: nav.chosen ? Theme.text : Theme.muted
            }
            Text {
                Layout.fillWidth: true
                Layout.rightMargin: 10
                text: nav.text
                textFormat: Text.PlainText
                color: nav.chosen ? Theme.text : Theme.secondary
                font.pixelSize: Theme.fontBody
                font.weight: nav.chosen ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // Navegação da loja.
        Flickable {
            Layout.preferredWidth: 232
            Layout.fillHeight: true
            contentWidth: width
            contentHeight: side.implicitHeight + 40
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            ColumnLayout {
                id: side
                x: 12
                y: 24
                width: parent.width - 24
                spacing: 2

                Text {
                    textFormat: Text.PlainText
                    Layout.leftMargin: 10
                    Layout.bottomMargin: Theme.gap
                    text: qsTr("Loja")
                    color: Theme.text
                    font.pixelSize: Theme.fontHeading
                    font.weight: Font.DemiBold
                }
                Repeater {
                    model: root.sections
                    NavItem {
                        required property var modelData
                        text: modelData.title
                        iconName: modelData.icon
                        chosen: root.tab === modelData.key && root.connectorId === ""
                        onClicked: root.show(modelData.key)
                    }
                }

                SectionLabel {
                    Layout.leftMargin: 10
                    Layout.topMargin: Theme.padLarge
                    Layout.bottomMargin: 4
                    text: qsTr("Seus apps")
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    Layout.leftMargin: 10
                    Layout.rightMargin: 10
                    visible: root.mine.length === 0
                    text: qsTr("Os apps que você conectar aparecem aqui.")
                    color: Theme.faint
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.Wrap
                }
                Repeater {
                    model: root.mine
                    AbstractButton {
                        id: owned
                        required property var modelData
                        readonly property var state: root.appPhases[modelData.phase] || root.appPhases.available
                        readonly property bool chosen: root.connectorId === modelData.id
                        Layout.fillWidth: true
                        implicitHeight: 36
                        hoverEnabled: true
                        Accessible.name: modelData.name
                        onClicked: root.openConnector(modelData.id, false)
                        background: Rectangle {
                            radius: Theme.radius
                            color: owned.chosen ? Theme.raised : owned.hovered ? Theme.hover : "transparent"
                        }
                        contentItem: RowLayout {
                            spacing: Theme.gap
                            AppLogo {
                                Layout.leftMargin: 8
                                icon: owned.modelData.icon || ""
                                size: 22
                            }
                            Text {
                                Layout.fillWidth: true
                                text: owned.modelData.name
                                textFormat: Text.PlainText
                                color: owned.chosen ? Theme.text : Theme.secondary
                                font.pixelSize: Theme.fontBody
                                elide: Text.ElideRight
                            }
                            Rectangle {
                                Layout.rightMargin: 10
                                implicitWidth: 8
                                implicitHeight: 8
                                radius: 4
                                color: owned.state.tone === "good" ? Theme.success
                                     : owned.state.tone === "warn" ? Theme.warning
                                     : owned.state.tone === "bad" ? Theme.danger : Theme.faint
                            }
                        }
                    }
                }
            }
        }
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 1
            color: Theme.border
        }

        // A página de um canal de conversa (WhatsApp, Telegram ou Discord).
        Loader {
            Layout.fillWidth: true
            Layout.fillHeight: true
            active: root.channelOf(root.connectorId) !== null
            visible: active
            sourceComponent: WhatsAppPage {
                channel: root.channelOf(root.connectorId)
                connectNow: root.connectNow
                onBack: root.show("apps")
                onOpenBot: id => root.openBot(id)
            }
        }
        // A página de um conector.
        Loader {
            Layout.fillWidth: true
            Layout.fillHeight: true
            active: root.connectorId !== "" && root.channelOf(root.connectorId) === null
            visible: active
            sourceComponent: ConnectorPage {
                connectorId: root.connectorId
                connectNow: root.connectNow
                onBack: root.show("apps")
                onTryPrompt: text => root.tryPrompt(text)
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: root.connectorId === ""

            ColumnLayout {
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.topMargin: 32
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(1100, parent.width - 64)
                spacing: Theme.pad

                PageHeader {
                    Layout.fillWidth: true
                    heading: root.section.title
                    subtitle: root.section.subtitle
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.pad
                    AppTextField {
                        id: search
                        Layout.fillWidth: true
                        placeholderText: "Buscar em " + root.section.title.toLowerCase()
                        Accessible.name: qsTr("Buscar")
                    }
                    AppButton {
                        visible: root.tab === "apps"
                        iconName: "plus"
                        text: qsTr("Adicionar personalizado")
                        enabled: Connectors.available
                        onClicked: customDialog.begin()
                    }
                    AppButton {
                        visible: root.tab === "skills"
                        iconName: "plus"
                        kind: "primary"
                        text: qsTr("Criar habilidade")
                        onClicked: root.editSkill("")
                    }
                }

                // Agentes prontos.
                GridView {
                    id: agentGrid
                    visible: root.tab === "agents"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    readonly property int columns: Math.max(1, Math.floor(width / 340))
                    cellWidth: width / columns
                    cellHeight: 172
                    model: root.templates
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}
                    delegate: Item {
                        id: cell
                        required property var modelData
                        readonly property int skillCount: (modelData.skills || []).length
                        width: agentGrid.cellWidth
                        height: agentGrid.cellHeight
                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: 6
                            radius: Theme.radiusLarge
                            color: Theme.surface
                            border.width: 1
                            border.color: Theme.border
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 16
                                spacing: 8
                                RowLayout {
                                    spacing: Theme.pad
                                    Avatar {
                                        size: 44
                                        icon: cell.modelData.icon || "flabot"
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Text {
                                            Layout.fillWidth: true
                                            text: cell.modelData.name
                                            textFormat: Text.PlainText
                                            color: Theme.text
                                            font.pixelSize: Theme.fontTitle
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideRight
                                        }
                                        Text {
                                            textFormat: Text.PlainText
                                            text: cell.modelData.category || ""
                                            color: Theme.faint
                                            font.pixelSize: Theme.fontSmall
                                        }
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    text: cell.modelData.summary || ""
                                    textFormat: Text.PlainText
                                    color: Theme.muted
                                    font.pixelSize: Theme.fontBody
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                }
                                RowLayout {
                                    Text {
                                        textFormat: Text.PlainText
                                        Layout.fillWidth: true
                                        text: cell.skillCount === 0 ? "" : cell.skillCount === 1 ? "1 habilidade" : cell.skillCount + " habilidades"
                                        color: Theme.faint
                                        font.pixelSize: Theme.fontSmall
                                    }
                                    AppButton {
                                        implicitHeight: 32
                                        text: root.adding === cell.modelData.id ? "Adicionando…" : "Adicionar"
                                        enabled: root.adding === "" && Bots.defaultChoice.agent !== ""
                                        onClicked: {
                                            root.adding = cell.modelData.id
                                            Store.prepareAgent(cell.modelData.id)
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        anchors.centerIn: parent
                        visible: agentGrid.count === 0
                        text: qsTr("Nenhum agente encontrado.")
                        color: Theme.faint
                        font.pixelSize: Theme.fontBody
                    }
                }

                // Apps: os conectores do catálogo, por categoria.
                Flickable {
                    id: appsView
                    visible: root.tab === "apps"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    contentWidth: width
                    contentHeight: appsColumn.implicitHeight + 32
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}

                    ColumnLayout {
                        id: appsColumn
                        width: appsView.width
                        spacing: Theme.gap

                        AppButton {
                            visible: root.category !== ""
                            kind: "ghost"
                            iconName: "back"
                            text: qsTr("Todas as categorias")
                            onClicked: root.category = ""
                        }
                        Repeater {
                            model: root.groups.filter(group => root.category === "" || group.name === root.category)
                            ColumnLayout {
                                id: group
                                required property var modelData
                                readonly property bool whole: root.category !== "" || root.needle !== ""
                                readonly property var shown: whole ? modelData.items : modelData.items.slice(0, root.preview)
                                Layout.fillWidth: true
                                Layout.bottomMargin: Theme.pad
                                spacing: Theme.gap

                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: Theme.gap
                                    Text {
                                        text: group.modelData.name
                                        textFormat: Text.PlainText
                                        color: Theme.text
                                        font.pixelSize: Theme.fontTitle
                                        font.weight: Font.DemiBold
                                    }
                                    Text {
                                        textFormat: Text.PlainText
                                        text: group.modelData.items.length
                                        color: Theme.faint
                                        font.pixelSize: Theme.fontBody
                                    }
                                    Item {
                                        Layout.fillWidth: true
                                    }
                                    AppButton {
                                        visible: !group.whole && group.modelData.items.length > root.preview
                                        kind: "ghost"
                                        text: qsTr("Ver tudo")
                                        onClicked: root.category = group.modelData.name
                                    }
                                }
                                GridLayout {
                                    Layout.fillWidth: true
                                    columns: appsView.width >= 720 ? 2 : 1
                                    columnSpacing: Theme.pad
                                    rowSpacing: Theme.gap
                                    Repeater {
                                        model: group.shown
                                        AbstractButton {
                                            id: app
                                            required property var modelData
                                            readonly property var state: root.appPhases[modelData.phase] || root.appPhases.available
                                            Layout.fillWidth: true
                                            Layout.preferredWidth: 1
                                            implicitHeight: 68
                                            hoverEnabled: true
                                            Accessible.name: modelData.name
                                            onClicked: root.openConnector(modelData.id, false)
                                            background: Rectangle {
                                                radius: Theme.radiusLarge
                                                color: app.hovered ? Theme.raised : Theme.surface
                                                border.width: 1
                                                border.color: app.hovered ? Theme.borderStrong : Theme.border
                                            }
                                            contentItem: RowLayout {
                                                spacing: Theme.pad
                                                AppLogo {
                                                    Layout.leftMargin: 12
                                                    icon: app.modelData.icon || ""
                                                    size: 44
                                                }
                                                ColumnLayout {
                                                    Layout.fillWidth: true
                                                    spacing: 2
                                                    Text {
                                                        Layout.fillWidth: true
                                                        text: app.modelData.name
                                                        textFormat: Text.PlainText
                                                        color: Theme.text
                                                        font.pixelSize: Theme.fontChat
                                                        font.weight: Font.DemiBold
                                                        elide: Text.ElideRight
                                                    }
                                                    Text {
                                                        Layout.fillWidth: true
                                                        text: app.modelData.pending > 0 ? (root.channelOf(app.modelData.id) !== null ? "Solicitações esperando a sua aprovação." : "Ferramentas esperando a sua aprovação.") : (app.modelData.tagline || "")
                                                        textFormat: Text.PlainText
                                                        color: app.modelData.pending > 0 ? Theme.warning : Theme.muted
                                                        font.pixelSize: Theme.fontSmall
                                                        elide: Text.ElideRight
                                                    }
                                                }
                                                Chip {
                                                    Layout.rightMargin: 12
                                                    visible: app.modelData.connected === true
                                                    text: app.state.text
                                                    tone: app.state.tone
                                                }
                                                AppButton {
                                                    Layout.rightMargin: 12
                                                    visible: app.modelData.connected !== true
                                                    implicitHeight: 32
                                                    iconName: "plus"
                                                    text: qsTr("Conectar")
                                                    enabled: root.channelOf(app.modelData.id) !== null ? root.channelOf(app.modelData.id).available : Connectors.available
                                                    onClicked: root.openConnector(app.modelData.id, true)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            Layout.topMargin: 48
                            visible: root.apps.length === 0
                            horizontalAlignment: Text.AlignHCenter
                            text: !Connectors.available ? "Os apps precisam do hub do zabot, que não subiu nesta sessão."
                                : root.needle === "" ? "Nenhum app no catálogo. Adicione um personalizado."
                                : "Nenhum app encontrado."
                            color: Theme.faint
                            font.pixelSize: Theme.fontBody
                            wrapMode: Text.Wrap
                        }
                    }
                }

                // Habilidades: a biblioteca do dono e o que o catálogo oferece.
                Flickable {
                    id: skillsView
                    visible: root.tab === "skills"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    contentWidth: width
                    contentHeight: skillsColumn.implicitHeight + 32
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar {}

                    ColumnLayout {
                        id: skillsColumn
                        width: skillsView.width
                        spacing: Theme.gap

                        SectionLabel {
                            visible: root.library.length > 0
                            text: qsTr("Na sua biblioteca")
                        }
                        Repeater {
                            model: root.library
                            SkillCard {
                                required property var modelData
                                Layout.fillWidth: true
                                skill: modelData
                                bots: root.bots
                                installed: true
                                onEdit: root.editSkill(modelData.id)
                                onAssign: (botId, on) => root.assign(botId, modelData.id, on)
                            }
                        }
                        SectionLabel {
                            Layout.topMargin: Theme.pad
                            visible: root.offered.length > 0
                            text: qsTr("Do catálogo")
                        }
                        Repeater {
                            model: root.offered
                            SkillCard {
                                required property var modelData
                                Layout.fillWidth: true
                                skill: modelData
                                onInstall: Store.installSkill(modelData.id)
                            }
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            Layout.topMargin: 48
                            visible: root.library.length + root.offered.length === 0
                            horizontalAlignment: Text.AlignHCenter
                            text: root.needle === "" ? "Nenhuma habilidade ainda. Crie a primeira." : "Nenhuma habilidade encontrada."
                            color: Theme.faint
                            font.pixelSize: Theme.fontBody
                        }
                    }
                }
            }
        }
    }

    CustomConnectorDialog {
        id: customDialog
        onAdded: id => root.openConnector(id, true)
    }

    Popup {
        id: editor
        property string skillId: ""
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(640, parent ? parent.width - 48 : 640)
        height: Math.min(680, parent ? parent.height - 48 : 680)
        modal: true
        focus: true
        padding: 8
        closePolicy: Popup.CloseOnEscape
        Overlay.modal: Rectangle {
            color: Theme.scrim
        }
        background: Rectangle {
            radius: Theme.radiusLarge
            color: Theme.bg
            border.width: 1
            border.color: Theme.borderStrong
        }
        contentItem: ColumnLayout {
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: Theme.pad
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: editor.skillId === "" ? "Nova habilidade" : "Editar habilidade"
                    color: Theme.text
                    font.pixelSize: Theme.fontHeading
                    font.weight: Font.DemiBold
                }
                IconButton {
                    iconName: "close"
                    tip: qsTr("Fechar")
                    onClicked: editor.close()
                }
            }
            Loader {
                Layout.fillWidth: true
                Layout.fillHeight: true
                active: editor.visible
                sourceComponent: SkillEditor {
                    skillId: editor.skillId
                    onDone: editor.close()
                }
            }
        }
    }
}
