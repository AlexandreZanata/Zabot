import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Janela principal: trilho, lista de agentes, a conversa (ou a criação de um agente) e o painel do
// agente à direita.
ApplicationWindow {
    id: window
    width: 1360
    height: 860
    // Janelas pequenas (auditoria 8 item 18): abaixo de 1200 px a lista de agentes cede lugar ao
    // painel da direita; abaixo de 900 px ela vira opcional, aberta pelo botão da barra.
    minimumWidth: 720
    minimumHeight: 600
    visible: true
    title: qsTr("zabot")
    color: Theme.frame

    // A área aberta: `agents`, uma das de `areas`, ou `settings`. As rotinas não são uma área:
    // cada uma mora nas configurações do agente que a executa.
    property string area: "agents"
    readonly property var areas: [
        { key: "agents", icon: "bot", title: qsTr("Agentes") },
        { key: "dev", icon: "terminal", title: qsTr("Dev") },
        { key: "activity", icon: "gauge", title: qsTr("Atividade") },
        { key: "store", icon: "store", title: qsTr("Loja") }
    ]
    readonly property bool inAgents: area === "agents"
    property bool restored: false
    onAreaChanged: {
        if (restored)
            Ui.setValue("area", area)
    }

    property string selectedBot: ""
    // O canal compartilhado aberto (DEC-180); vazio mostra a conversa do agente.
    property string selectedRoom: ""
    property bool creating: false
    property bool toolsOpen: false
    property bool listOpen: true
    readonly property bool narrow: width < 1200
    readonly property bool compact: width < 900
    /// A lista aberta à mão numa janela estreita (não fica gravada).
    property bool compactList: false
    readonly property bool listShown: compact ? (compactList && !toolsOpen) : (listOpen && !(narrow && toolsOpen))
    function toggleList() {
        if (compact)
            compactList = !compactList
        else
            listOpen = !listOpen
    }
    readonly property int listWidth: Math.max(280, Math.min(480, Math.round(width * 0.26)))
    readonly property var bot: {
        Bots.revision // reavalia quando as definições mudam
        return selectedBot === "" ? ({}) : Bots.bot(selectedBot)
    }

    function selectBot(id) {
        area = "agents"
        creating = false
        selectedRoom = ""
        selectedBot = id
        Bots.current = id
        Ui.setValue("bot", id)
        compactList = false
        if (id === "") {
            Chat.closeBot()
            return
        }
        Chat.newFrom = Bots.takeUnread(id)
        Chat.openBot(id)
        chat.focusInput()
    }

    onToolsOpenChanged: Ui.setValue("tools", toolsOpen)
    onListOpenChanged: Ui.setValue("list", listOpen)

    function editBot(id) {
        if (window.selectedBot !== id || window.creating)
            selectBot(id)
        toolsOpen = true
        tools.show("settings")
    }

    /// Um exemplo de pedido (de um app da loja) vira rascunho na conversa do agente aberto.
    function draftPrompt(text) {
        if (selectedBot === "" && Bots.total > 0)
            selectBot(Bots.idAt(0))
        if (selectedBot === "") {
            startCreate()
            return
        }
        area = "agents"
        creating = false
        chat.draft(text)
    }

    function selectRoom(id) {
        area = "agents"
        creating = false
        toolsOpen = false
        compactList = false
        selectedRoom = id
    }

    function startCreate() {
        area = "agents"
        creating = true
        selectedRoom = ""
        toolsOpen = false
        createPage.start()
    }

    Component.onCompleted: {
        // Os modelos dos agentes de confiança ficam lidos antes de alguém abrir o seletor.
        Bots.probeMissing()
        // Volta para onde o dono estava: o agente aberto e os painéis.
        toolsOpen = Ui.value("tools", false)
        listOpen = Ui.value("list", true)
        const last = Ui.value("bot", "")
        if (Bots.total > 0)
            selectBot(Bots.bot(last).botId !== undefined ? last : Bots.idAt(0))
        else
            startCreate()
        const where = Ui.value("area", "agents")
        if (where === "settings" || areas.some(a => a.key === where))
            area = where
        restored = true
    }

    // DEC-235: qualquer tela pede para abrir uma área (o "+" do seletor de modelos).
    Connections {
        target: Ui
        function onNavigateRequested(area, section) {
            if (section !== "")
                Ui.setValue(area + ".section", section)
            window.area = area
        }
    }

    Connections {
        target: Bots
        function onFailed(message) {
            toast.show(message)
        }
        function onDuplicated(id) {
            window.selectBot(id)
            window.editBot(id)
        }
        function onRevisionChanged() {
            // O bot aberto foi apagado por fora: abre o primeiro que restou.
            if (window.selectedBot !== "" && Bots.bot(window.selectedBot).botId === undefined)
                window.selectBot(Bots.total > 0 ? Bots.idAt(0) : "")
        }
    }
    // Instalação de agente (DEC-114): o programa novo entra nos seletores e o zabot lê os modelos.
    Connections {
        target: Setup
        function onInstallFinished(agent, ok, message) {
            if (ok) {
                Bots.reloadAgents()
                Bots.probeMissing()
                toast.show("Instalação concluída.", "success")
            } else {
                toast.show(message)
            }
        }
    }
    Connections {
        target: Chat
        function onFailed(message) {
            toast.show(message)
        }
    }
    Connections {
        target: Routines
        function onFailed(message) {
            toast.show(message)
        }
        function onSaved() {
            Bots.refresh()
        }
        function onRemoved() {
            Bots.refresh()
        }
        function onCopied(command) {
            toast.show(qsTr("Comando copiado. Ele espera a rotina terminar."), "success")
        }
    }
    // Registro de atenção (DEC-190..192): a janela diz se está em foco ou à vista, e o aviso de um
    // pedido novo (já decidido pela regra pura) vira toast; urgente com a janela sem foco, a barra
    // de tarefas pisca.
    Binding {
        target: Attention
        property: "windowFocused"
        value: window.active
    }
    Binding {
        target: Attention
        property: "windowShown"
        value: window.visible && window.visibility !== Window.Minimized
    }
    Connections {
        target: Attention
        function onNotice(title, body, urgency) {
            if (!window.visible)
                return
            toast.show(title + ": " + body, urgency === "high" ? "warning" : "info")
            if (urgency === "high" && !window.active)
                window.alert(0)
        }
        function onFailed(message) {
            toast.show(message)
        }
    }
    Connections {
        target: Connectors
        function onFailed(message) {
            toast.show(message)
        }
        function onNotice(message) {
            toast.show(message, "info")
        }
        function onRevisionChanged() {
            Bots.refresh()
        }
    }
    // O agente quer o navegador e ele não está aberto (DEC-92): abre no painel se a conversa dele
    // é a que está na tela; senão recusa, para o agente avisar em vez de esperar.
    Connections {
        target: typeof Browsers !== "undefined" ? Browsers : null
        ignoreUnknownSignals: true
        function onOpenRequested(bot) {
            if (bot === window.selectedBot && !window.creating) {
                window.toolsOpen = true
                tools.show("browser")
            } else {
                Browsers.refuse(bot, "O navegador deste agente só abre com a conversa dele aberta no zabot. Peça ao dono para abrir a conversa.")
            }
        }
    }
    Connections {
        target: Background
        function onFailed(message) {
            toast.show(message)
        }
    }
    Connections {
        target: Store
        function onFailed(message) {
            toast.show(message)
        }
    }
    Connections {
        target: Knowledge
        function onFailed(message) {
            toast.show(message)
        }
    }
    Connections {
        target: Approvals
        function onFailed(message) {
            toast.show(message)
        }
        // Pedido novo com a janela sem foco (auditoria 8 item 2): a barra de tarefas pisca até o
        // dono voltar. Com a janela oculta (segundo plano) não há onde piscar; ver DEC-166.
        function onPendingChanged() {
            const count = Approvals.pending.length
            if (count > window.approvalCount && !window.active && window.visible)
                window.alert(0)
            window.approvalCount = count
        }
    }
    property int approvalCount: 0
    Connections {
        target: Qt.application
        function onStateChanged() {
            // De volta ao app: o que chegou com a janela em segundo plano vira "NOVAS".
            if (Qt.application.state === Qt.ApplicationActive && window.selectedBot !== "") {
                const first = Bots.takeUnread(window.selectedBot)
                if (first !== "")
                    Chat.newFrom = first
            }
        }
    }

    // Links de texto de terceiros passam por confirmação antes do navegador (DEC-132).
    Connections {
        target: Actions
        function onLinkRequested(address, host) {
            linkDialog.ask(address, host)
        }
        function onNotice(message) {
            toast.show(message, "warning")
        }
    }
    LinkDialog {
        id: linkDialog
        onAccepted: address => Actions.openWeb(address)
    }

    // Janela escondida ou minimizada: a conversa atualiza devagar (DEC-133).
    onVisibilityChanged: Chat.setShown(visible && visibility !== Window.Minimized)
    onVisibleChanged: Chat.setShown(visible && visibility !== Window.Minimized)

    // Sair com agente trabalhando pede confirmação (DEC-133): o turno em andamento seria cortado.
    property bool quitConfirmed: false
    function requestQuit() {
        const busy = Bots.busyCount()
        if (busy > 0 && !quitConfirmed) {
            quitDialog.message = busy === 1
                    ? "Um agente está trabalhando agora. Sair interrompe o que ele está fazendo."
                    : busy + " agentes estão trabalhando agora. Sair interrompe o que eles estão fazendo."
            quitDialog.ask(null)
            return false
        }
        Background.quit()
        return true
    }
    onClosing: close => {
        if (Background.keepRunning || quitConfirmed)
            return
        if (Bots.busyCount() > 0) {
            close.accepted = false
            requestQuit()
        }
    }
    ConfirmDialog {
        id: quitDialog
        heading: qsTr("Sair do zabot?")
        confirmText: qsTr("Sair mesmo assim")
        destructive: true
        onConfirmed: {
            window.quitConfirmed = true
            Background.quit()
        }
    }

    Shortcut {
        sequence: "Ctrl+Q"
        onActivated: window.requestQuit()
    }

    // Paleta de comandos (Ctrl+K) e busca em todas as conversas (Ctrl+Shift+F), DEC-162 e DEC-165.
    readonly property var paletteActions: [
        { key: "new-agent", icon: "plus", title: qsTr("Novo agente"), hint: "Ctrl+N" },
        { key: "new-topic", icon: "topics", title: qsTr("Novo tópico"), hint: "Ctrl+T" },
        { key: "search", icon: "search", title: qsTr("Buscar em todas as conversas"), hint: "Ctrl+Shift+F" },
        { key: "find", icon: "search", title: qsTr("Buscar nesta conversa"), hint: "Ctrl+F" },
        { key: "agents", icon: "bot", title: qsTr("Ir para Agentes"), hint: "" },
        { key: "dev", icon: "terminal", title: qsTr("Ir para o modo Dev"), hint: "" },
        { key: "activity", icon: "gauge", title: qsTr("Ir para Atividade"), hint: "" },
        { key: "store", icon: "store", title: qsTr("Ir para a Loja"), hint: "" },
        { key: "settings", icon: "settings", title: qsTr("Configurações"), hint: "Ctrl+," },
        { key: "agent-settings", icon: "sliders", title: qsTr("Configurações do agente aberto"), hint: "" },
        { key: "theme", icon: "palette", title: qsTr("Alternar tema claro e escuro"), hint: "" },
        { key: "tools", icon: "panel", title: qsTr("Mostrar ou esconder o painel do agente"), hint: "" },
        { key: "list", icon: "sidebar", title: qsTr("Mostrar ou esconder a lista de agentes"), hint: "" }
    ]
    function runCommand(kind, key) {
        if (kind === "bot") {
            selectBot(key)
            return
        }
        switch (key) {
        case "new-agent": startCreate(); break
        case "new-topic":
            if (chatReady)
                Chat.newTopic()
            break
        case "search": searchDialog.start(""); break
        case "find":
            if (chatReady)
                chat.find()
            break
        case "agents":
        case "dev":
        case "activity":
        case "store":
        case "settings": area = key; break
        case "agent-settings":
            if (selectedBot !== "")
                editBot(selectedBot)
            break
        case "theme": App.theme = Theme.light ? "dark" : "light"; break
        case "tools": toolsOpen = !toolsOpen; break
        case "list": toggleList(); break
        }
    }
    CommandPalette {
        id: palette
        actions: window.paletteActions
        onRun: (kind, key) => window.runCommand(kind, key)
    }
    SearchDialog {
        id: searchDialog
        onReveal: (bot, topic, message) => {
            window.selectBot(bot)
            Qt.callLater(() => {
                if (topic !== "")
                    Chat.selectTopic(topic)
                chat.reveal(message)
            })
        }
    }
    Shortcut {
        sequence: "Ctrl+K"
        onActivated: palette.start()
    }
    Shortcut {
        sequence: "Ctrl+Shift+F"
        onActivated: searchDialog.start("")
    }
    // Atalhos de navegação (DEC-133).
    readonly property bool chatReady: window.inAgents && window.selectedBot !== "" && !window.creating
    function cycleTab(step) {
        const list = Chat.tabs
        if (list.length < 2)
            return
        const at = list.findIndex(t => t.id === Chat.topicId)
        Chat.selectTopic(list[(at + step + list.length) % list.length].id)
    }
    Shortcut {
        sequence: "Ctrl+Tab"
        enabled: window.chatReady
        onActivated: window.cycleTab(1)
    }
    Shortcut {
        sequence: "Ctrl+Shift+Tab"
        enabled: window.chatReady
        onActivated: window.cycleTab(-1)
    }
    function selectTab(index) {
        const list = Chat.tabs
        if (index < list.length)
            Chat.selectTopic(list[index].id)
    }
    Shortcut {
        sequence: "Ctrl+1"
        enabled: window.chatReady
        onActivated: window.selectTab(0)
    }
    Shortcut {
        sequence: "Ctrl+2"
        enabled: window.chatReady
        onActivated: window.selectTab(1)
    }
    Shortcut {
        sequence: "Ctrl+3"
        enabled: window.chatReady
        onActivated: window.selectTab(2)
    }
    Shortcut {
        sequence: "Ctrl+4"
        enabled: window.chatReady
        onActivated: window.selectTab(3)
    }
    Shortcut {
        sequence: "Ctrl+5"
        enabled: window.chatReady
        onActivated: window.selectTab(4)
    }
    Shortcut {
        sequence: "Ctrl+6"
        enabled: window.chatReady
        onActivated: window.selectTab(5)
    }
    Shortcut {
        sequence: "Ctrl+7"
        enabled: window.chatReady
        onActivated: window.selectTab(6)
    }
    Shortcut {
        sequence: "Ctrl+8"
        enabled: window.chatReady
        onActivated: window.selectTab(7)
    }
    Shortcut {
        sequence: "Ctrl+9"
        enabled: window.chatReady
        onActivated: window.selectTab(8)
    }

    Shortcut {
        sequence: "Ctrl+L"
        enabled: window.chatReady
        onActivated: chat.focusInput()
    }
    Shortcut {
        sequence: "Ctrl+,"
        onActivated: window.area = "settings"
    }
    Shortcut {
        sequence: "Ctrl+N"
        onActivated: window.startCreate()
    }
    Shortcut {
        sequence: "Ctrl+T"
        enabled: window.inAgents && window.selectedBot !== "" && !window.creating
        onActivated: Chat.newTopic()
    }
    Shortcut {
        sequence: "Ctrl+W"
        enabled: window.inAgents && window.selectedBot !== "" && !window.creating
        onActivated: Chat.closeTab(Chat.topicId)
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        // Debaixo do navegador em tela cheia nada precisa desenhar nem animar (DEC-94).
        visible: !Theme.covered

        NavRail {
            Layout.fillHeight: true
            area: window.area
            areas: window.areas
            onGo: key => window.area = key
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // Versão nova pronta (DEC-239).
            UpdateBanner {
                Layout.fillWidth: true
                Layout.preferredHeight: implicitHeight
                onOpenSettings: Ui.navigate("settings", "updates")
            }
            Item {
                visible: !window.inAgents
                Layout.fillWidth: true
                Layout.preferredHeight: 10
            }
            TopBar {
                visible: window.inAgents
                Layout.fillWidth: true
                bot: window.bot
                creating: window.creating
                canCancel: Bots.total > 0
                draft: createPage.form
                listWidth: window.listWidth
                listOpen: window.listShown
                toolsOpen: window.toolsOpen
                onToggleList: window.toggleList()
                onToggleTools: window.toolsOpen = !window.toolsOpen
                onCancelCreate: window.selectBot(window.selectedBot !== "" ? window.selectedBot : Bots.idAt(0))
                tabs: Chat.tabs
                topics: Chat.topics
                topic: Chat.topicId
                onNewTopic: Chat.newTopic()
                onSelectTopic: id => Chat.selectTopic(id)
                onCloseTab: id => Chat.closeTab(id)
                onModelPicked: (agent, model, effort) => {
                    // Só a escolha do modelo: o resto da definição fica como está (auditoria 3.6 item 12).
                    const next = { agent: agent, model: model, effort: effort }
                    if (agent !== window.bot.agent)
                        next.account = ""
                    else
                        next.account = window.bot.account || ""
                    Bots.patch(window.bot.botId, next)
                }
            }

            // O painel claro sobre a moldura: lista, conversa e ferramentas.
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Theme.bg
                radius: Theme.radius
                clip: true
                // Só o canto de cima à esquerda fica arredondado.
                Rectangle {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    width: parent.width / 2
                    height: parent.height
                    color: parent.color
                    z: -1
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    width: parent.width
                    height: parent.height / 2
                    color: parent.color
                    z: -1
                }

                Loader {
                    anchors.fill: parent
                    active: !window.inAgents && window.area !== "dev"
                    visible: active
                    sourceComponent: window.area === "store" ? storeArea
                                   : window.area === "settings" ? settingsArea
                                   : window.area === "activity" ? activityArea : null
                }
                // Dev mode (EXT-1, ADR-0022): once opened, it stays alive behind the other areas.
                Loader {
                    anchors.fill: parent
                    active: window.area === "dev" || item !== null
                    visible: window.area === "dev"
                    sourceComponent: DevPage {
                        onFailed: message => toast.show(message)
                    }
                }
                Component {
                    id: activityArea
                    ActivityPage {
                        onOpenTopic: (bot, topic) => {
                            window.selectBot(bot)
                            if (topic !== "")
                                Qt.callLater(() => Chat.selectTopic(topic))
                        }
                        onOpenRoutines: bot => {
                            window.selectBot(bot)
                            window.toolsOpen = true
                            tools.showRoutines()
                        }
                    }
                }
                Component {
                    id: storeArea
                    StorePage {
                        onOpenBot: id => window.selectBot(id)
                        onTryPrompt: text => window.draftPrompt(text)
                    }
                }
                Component {
                    id: settingsArea
                    SettingsPage {}
                }

                RowLayout {
                    anchors.fill: parent
                    spacing: 0
                    visible: window.inAgents

                    AgentList {
                        Layout.preferredWidth: window.listWidth
                        Layout.fillHeight: true
                        visible: window.listShown
                        selected: window.creating ? "" : window.selectedBot
                        onSelect: id => window.selectBot(id)
                        onCreateBot: window.startCreate()
                        onEditBot: id => window.editBot(id)
                        selectedRoom: window.creating ? "" : window.selectedRoom
                        onSelectRoom: id => window.selectRoom(id)
                        onCreateRoom: newChannel.start()
                        // DEC-228: "Gerenciar Contas…" abre a tela de provedores.
                        onManageAccounts: {
                            Ui.setValue("settings.section", "providers")
                            window.area = "settings"
                        }
                        onNewTopic: id => {
                            if (window.selectedBot !== id || window.creating)
                                window.selectBot(id)
                            Chat.newTopic()
                        }
                    }
                    Rectangle {
                        Layout.fillHeight: true
                        Layout.preferredWidth: 1
                        visible: window.listShown
                        color: Theme.border
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        ChatPage {
                            id: chat
                            anchors.fill: parent
                            visible: !window.creating && window.selectedBot !== "" && window.selectedRoom === ""
                            bot: window.bot
                            onChangeModel: window.editBot(window.selectedBot)
                            onOpenTopic: (bot, topic) => {
                                window.selectBot(bot)
                                if (topic !== "")
                                    Qt.callLater(() => Chat.selectTopic(topic))
                            }
                        }
                        ChannelPage {
                            anchors.fill: parent
                            visible: !window.creating && window.selectedRoom !== ""
                            roomId: window.selectedRoom
                        }
                        CreatePage {
                            id: createPage
                            anchors.fill: parent
                            visible: window.creating
                            onCreated: id => window.selectBot(id)
                        }
                        // Primeiros passos, só no primeiro uso (auditoria 8 item 20).
                        FirstRunChecklist {
                            visible: App.firstRun
                            z: 10
                            anchors.top: parent.top
                            anchors.right: parent.right
                            anchors.margins: 16
                            width: Math.min(400, parent.width - 32)
                            onOpenProviders: window.area = "settings"
                            onCreateAgent: window.startCreate()
                            onOpenStore: window.area = "store"
                        }
                    }

                    ToolsPanel {
                        id: tools
                        Layout.preferredWidth: tools.panelWidth
                        maxWidth: Math.max(tools.minWidth, window.width - (window.listShown ? window.listWidth : 0) - (window.compact ? 300 : 460))
                        Layout.fillHeight: true
                        visible: window.toolsOpen && !window.creating && window.selectedBot !== "" && window.selectedRoom === ""
                        bot: window.bot
                        onClose: window.toolsOpen = false
                    }
                }
            }
        }
    }

    NewChannelDialog {
        id: newChannel
        onMade: id => window.selectRoom(id)
    }
    Connections {
        target: Rooms
        function onFailed(message) {
            toast.show(message)
        }
    }

    // Atualização obrigatória (DEC-239): cobre a janela até atualizar.
    UpdateRequiredOverlay {
        anchors.fill: parent
        onQuitRequested: window.requestQuit()
    }
    Connections {
        target: Updates
        function onFailed(message) {
            toast.show(message)
        }
    }

    Toast {
        id: toast
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 24
        // DEC-277: erro de escrita negada numa pasta que pode ser liberada ganha o botão.
        actionFor: function (text) {
            const folder = AgentFolders.deniedFolder(text)
            return folder !== "" ? { text: qsTr("Liberar pasta"), name: "allow-folder", payload: folder }
                                 : null
        }
        onActionTriggered: (name, payload) => {
            if (name === "allow-folder" && AgentFolders.add(payload))
                toast.show(qsTr("Pasta liberada para os agentes: %1. Tente de novo.").arg(payload),
                           "success")
        }
    }

    Connections {
        target: AgentFolders
        function onFailed(message) {
            toast.show(message)
        }
    }
}
