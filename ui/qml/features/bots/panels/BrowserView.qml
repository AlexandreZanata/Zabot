import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtWebEngine
import Zabot

// Navegador interno (DEC-89, DEC-91), com Qt WebEngine. Só é carregado quando o painel abre: até lá
// o Chromium não existe, e fechar o painel (voltar) destrói as páginas e libera a memória.
//
// Dois modos sobre as mesmas páginas (nada recarrega ao trocar):
// - **Painel:** as abas viram miniaturas vivas na barra lateral. Clique numa para abrir em tela cheia.
// - **Tela cheia:** o navegador cobre a janela, com abas (que levam o ícone do agente), endereço,
//   "Voltar ao chat" e uma barra de conversa com o agente por cima da página: a última resposta
//   aparece num cartão, o andamento numa pílula com "Assumir" (para o agente) e dá para mandar
//   mensagens sem sair do site.
//
// - Um perfil por bot (`<dados>/browser/<bot>`): logins e cookies de um agente não vazam para outro.
// - Só http, https, about, data e blob navegam; janelas novas viram abas; pedidos de câmera,
//   microfone, local etc. perguntam ao dono numa barra; downloads vão para `Downloads` da pasta do bot.
// - Busca e página inicial no estado da tela (`browser/searchUrl`, `browser/homeUrl`; Google de padrão).
// - As abas abertas ficam no estado da tela e voltam na próxima vez.
Item {
    id: root
    property string botId: ""
    property var bot: ({})
    readonly property string workdir: Bots.workdirPath(botId)
    readonly property string searchUrl: Ui.value("browser/searchUrl", "https://www.google.com/search?q=%s")
    readonly property string homeUrl: Ui.value("browser/homeUrl", "https://www.google.com/")
    /// Tela cheia: o navegador cobre a janela inteira.
    property bool full: false
    property bool chromeLoaded: false
    property int currentIndex: 0
    /// Muda quando uma página nasce ou some: as ligações que procuram a página de uma aba dependem dele.
    property int views: 0
    readonly property var current: views >= 0 && currentIndex >= 0 ? tabsRepeater.itemAt(currentIndex) : null
    readonly property string stateKey: "browser/tabs/" + botId
    property var closed: []
    property bool restoring: true
    /// Tamanho em que as páginas são desenhadas no painel: o último da tela cheia (as miniaturas
    /// mostram a página como ela fica aberta).
    property size pageSize: Qt.size(1280, 760)
    /// O dono assumiu o navegador (DEC-92): os pedidos do agente são recusados até ele devolver.
    property bool ownerControl: false
    /// O que o agente está fazendo agora no navegador ("Clicando em “Entrar”").
    property string agentStatus: ""
    /// O agente mexeu no navegador há pouco: a página ganha a borda e a pílula mostra o passo.
    property bool agentActive: false
    // Com páginas à vista, o app fica em modo calmo; em tela cheia, cobre o resto (DEC-94).
    readonly property bool showingPages: root.visible || root.full
    onShowingPagesChanged: Theme.calm = showingPages
    signal toast(string message)

    // --- O agente no navegador (DEC-92) --------------------------------------------------------

    BrowserAgent {
        id: agent
        browser: root
    }
    Timer {
        id: agentIdle
        interval: 4000
        onTriggered: root.agentActive = false
    }
    /// Pedido do hub, entregue pela ponte (`Browsers`).
    function agentCall(id, tool, args) {
        agent.run(Number(id), String(tool), String(args))
    }
    function tabCount() {
        return tabs.count
    }
    function tabView(index) {
        return tabsRepeater.itemAt(index)
    }
    function agentTouch(status) {
        agentStatus = status
        agentActive = true
        agentIdle.restart()
    }
    /// Destaca na tela o elemento em que o agente vai agir (coordenadas da `view`).
    function agentMark(view, x, y, w, h) {
        if (!view || !view.mark)
            return
        view.mark.x = x - 3
        view.mark.y = y - 3
        view.mark.width = w + 6
        view.mark.height = h + 6
        view.mark.flash()
    }
    function takeOver() {
        ownerControl = true
        agentActive = false
    }
    function handBack() {
        ownerControl = false
    }

    clip: true
    onFullChanged: {
        Theme.covered = full
        if (full)
            chromeLoaded = true
    }

    // --- Endereços -----------------------------------------------------------------------------

    function allowed(url) {
        const scheme = String(url).split(":")[0].toLowerCase()
        return ["http", "https", "about", "data", "blob"].indexOf(scheme) >= 0
    }
    /// O que o dono digitou: endereço (com ou sem `https://`) ou busca.
    function resolve(typed) {
        const text = typed.trim()
        if (text === "")
            return ""
        if (/^[a-z][a-z0-9+.-]*:/i.test(text) && !/^[^\s:]+:\d+(\/|$)/.test(text))
            return allowed(text) ? text : ""
        if (!/\s/.test(text) && (/\./.test(text) || /^localhost(:\d+)?(\/|$)/.test(text)))
            return "https://" + text
        return searchUrl.replace("%s", encodeURIComponent(text))
    }
    function display(url) {
        const text = String(url)
        return text === "about:blank" ? "" : text
    }
    function titleOf(view) {
        if (!view)
            return "Nova aba"
        if (view.title !== "")
            return view.title
        const url = display(view.url)
        return url !== "" ? url.replace(/^https?:\/\/(www\.)?/, "") : "Nova aba"
    }

    // --- Abas --------------------------------------------------------------------------------

    function openTab(url, focus) {
        tabs.append({ startUrl: url || root.homeUrl })
        if (focus !== false)
            currentIndex = tabs.count - 1
        save()
        return tabsRepeater.itemAt(tabs.count - 1)
    }
    function selectTab(index) {
        if (index < 0 || index >= tabs.count)
            return
        currentIndex = index
        save()
    }
    function closeTab(index) {
        if (index < 0 || index >= tabs.count)
            return
        const view = tabsRepeater.itemAt(index)
        const url = view ? String(view.url) : tabs.get(index).startUrl
        if (url !== "about:blank")
            closed = closed.concat([url]).slice(-20)
        tabs.remove(index)
        if (tabs.count === 0) {
            openTab(root.homeUrl)
            return
        }
        if (currentIndex >= index && currentIndex > 0)
            currentIndex = currentIndex - 1
        currentIndex = Math.min(currentIndex, tabs.count - 1)
        save()
    }
    function closeOthers(index) {
        for (let i = tabs.count - 1; i >= 0; --i) {
            if (i !== index)
                closeTab(i)
        }
    }
    function closeAll() {
        for (let i = tabs.count - 1; i > 0; --i)
            closeTab(i)
        closeTab(0)
    }
    function reopenClosed() {
        if (closed.length === 0)
            return
        const url = closed[closed.length - 1]
        closed = closed.slice(0, -1)
        openTab(url)
    }
    function save() {
        if (restoring)
            return
        const urls = []
        for (let i = 0; i < tabs.count; ++i) {
            const view = tabsRepeater.itemAt(i)
            const url = view ? String(view.url) : tabs.get(i).startUrl
            if (url !== "" && url !== "about:blank" && allowed(url))
                urls.push(url)
        }
        Ui.setValue(stateKey, { tabs: urls, current: currentIndex })
    }

    function go(typed) {
        const url = resolve(typed)
        if (url === "") {
            toast("Endereço não permitido. Use http ou https.")
            return
        }
        if (current)
            current.url = url
        else
            openTab(url)
        if (current)
            current.forceActiveFocus()
    }

    /// Abre a aba em tela cheia.
    function expand(index) {
        if (index !== undefined)
            selectTab(index)
        full = true
    }

    Component.onCompleted: {
        const win = root.Window.window
        if (win)
            pageSize = Qt.size(Math.max(800, win.width), Math.max(480, win.height - 100))
        restoreTabs()
        attachAgent()
        Theme.calm = showingPages
    }
    // O painel dá o bot depois de criar a tela: registra na ponte quando ele chega (ou muda).
    property string attachedBot: ""
    onBotIdChanged: {
        restoreTabs()
        attachAgent()
    }
    /// As abas salvas do bot voltam quando ele chega (o painel dá o bot depois de criar a tela).
    function restoreTabs() {
        if (botId === "" || !restoring)
            return
        const saved = Ui.value(stateKey, null)
        if (saved && saved.tabs && saved.tabs.length > 0) {
            for (const url of saved.tabs)
                tabs.append({ startUrl: url })
            currentIndex = Math.max(0, Math.min(saved.current || 0, tabs.count - 1))
        } else {
            tabs.append({ startUrl: root.homeUrl })
            currentIndex = 0
        }
        restoring = false
    }
    function attachAgent() {
        if (typeof Browsers === "undefined" || botId === attachedBot)
            return
        if (attachedBot !== "")
            Browsers.detach(attachedBot, root)
        attachedBot = botId
        if (botId !== "")
            Browsers.attach(botId, root)
    }
    Component.onDestruction: {
        Theme.calm = false
        Theme.covered = false
        if (typeof Browsers !== "undefined" && attachedBot !== "")
            Browsers.detach(attachedBot, root)
    }

    ListModel {
        id: tabs
    }

    // Perfil do bot. As propriedades valem antes da primeira página; o painel inteiro é recriado
    // ao trocar de bot.
    WebEngineProfile {
        id: profile
        storageName: "bot-" + root.botId
        offTheRecord: false
        persistentStoragePath: App.browserDataDir + "/" + root.botId
        cachePath: App.browserDataDir + "/" + root.botId + "/cache"
        httpCacheMaximumSize: 100 * 1024 * 1024
        persistentCookiesPolicy: WebEngineProfile.AllowPersistentCookies
        persistentPermissionsPolicy: WebEngineProfile.StoreInMemory
        downloadPath: root.workdir + "/Downloads"
        // Uma página não enche a pasta do agente sozinha (auditoria M2): programas e scripts não
        // baixam, há teto de tamanho e de downloads simultâneos.
        property int downloading: 0
        readonly property var blockedSuffixes: ["exe", "msi", "bat", "cmd", "com", "scr", "ps1", "vbs", "js", "jse",
            "wsf", "hta", "lnk", "reg", "jar", "sh", "app", "desktop", "appimage", "deb", "rpm", "dmg", "pkg"]
        onDownloadRequested: download => {
            const name = String(download.downloadFileName || "")
            const dot = name.lastIndexOf(".")
            const suffix = dot >= 0 ? name.slice(dot + 1).toLowerCase() : ""
            if (blockedSuffixes.indexOf(suffix) >= 0) {
                download.cancel()
                root.toast("Download bloqueado: " + name + " é um programa ou script")
                return
            }
            if (downloading >= 3 || download.totalBytes > 1024 * 1024 * 1024) {
                download.cancel()
                root.toast("Download recusado: " + name + (downloading >= 3 ? " (muitos ao mesmo tempo)" : " (maior que 1 GB)"))
                return
            }
            downloading += 1
            download.downloadDirectory = root.workdir + "/Downloads"
            download.accept()
            root.toast("Baixando " + name + " para Downloads do agente")
        }
        onDownloadFinished: download => {
            downloading = Math.max(0, downloading - 1)
            if (download.state === WebEngineDownloadRequest.DownloadCompleted)
                root.toast("Baixado: " + download.downloadFileName)
            else if (download.state === WebEngineDownloadRequest.DownloadInterrupted)
                root.toast("O download de " + download.downloadFileName + " falhou")
        }
    }

    Shortcut {
        sequences: ["Ctrl+T"]
        enabled: root.visible || root.full
        onActivated: root.openTab(root.homeUrl)
    }
    Shortcut {
        sequences: ["Ctrl+W"]
        enabled: root.full
        onActivated: root.closeTab(root.currentIndex)
    }
    Shortcut {
        sequences: ["Ctrl+Shift+T"]
        enabled: root.visible || root.full
        onActivated: root.reopenClosed()
    }
    Shortcut {
        sequences: ["F11"]
        enabled: root.visible || root.full
        onActivated: root.full = !root.full
    }

    // --- Painel: miniaturas das abas ---------------------------------------------------------

    Rectangle {
        id: compact
        anchors.fill: parent
        color: Theme.sidebar

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.gap
                Layout.topMargin: Theme.gap
                spacing: 2
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: tabs.count === 1 ? "1 aba" : tabs.count + " abas"
                    color: Theme.muted
                    font.pixelSize: Theme.fontSmall
                }
                IconButton {
                    iconName: "plus"
                    tip: qsTr("Nova aba (Ctrl+T)")
                    onClicked: {
                        root.openTab(root.homeUrl)
                        root.expand()
                    }
                }
                IconButton {
                    id: compactMore
                    iconName: "more"
                    tip: qsTr("Mais")
                    onClicked: compactMenu.popup(compactMore, 0, compactMore.height)
                }
                IconButton {
                    iconName: "expand"
                    tip: qsTr("Tela cheia (F11)")
                    onClicked: root.expand()
                }
            }

            // O agente está usando o navegador (DEC-92): o passo dele e "Assumir".
            Rectangle {
                objectName: "browserAgentStrip"
                Layout.fillWidth: true
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                Layout.topMargin: 4
                implicitHeight: 36
                visible: root.agentActive || root.ownerControl
                radius: Theme.radius
                color: Theme.raised
                border.width: 1
                border.color: root.ownerControl ? Theme.borderStrong : Theme.accent
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 4
                    spacing: 8
                    Avatar {
                        size: 18
                        icon: root.bot.icon || "flabot"
                        color: root.bot.color || ""
                    }
                    Text {
                        Layout.fillWidth: true
                        text: root.ownerControl ? "Você está no controle do navegador"
                            : (root.bot.name || "O agente") + ": " + root.agentStatus
                        textFormat: Text.PlainText
                        color: Theme.text
                        font.pixelSize: Theme.fontSmall
                        elide: Text.ElideRight
                    }
                    AppButton {
                        text: root.ownerControl ? "Devolver" : "Assumir"
                        kind: "ghost"
                        onClicked: root.ownerControl ? root.handBack() : root.takeOver()
                    }
                }
            }

            GridView {
                id: grid
                objectName: "browserThumbnails"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: tabs
                readonly property int columns: Math.max(1, Math.floor(width / 280))
                readonly property real ratio: root.pageSize.height / Math.max(1, root.pageSize.width)
                cellWidth: Math.max(1, Math.floor(width / columns))
                cellHeight: Math.round((cellWidth - 2 * Theme.pad) * ratio) + 48
                topMargin: Theme.gap
                ScrollIndicator.vertical: ScrollIndicator {}
                delegate: Item {
                    id: card
                    required property int index
                    readonly property var view: root.views >= 0 ? tabsRepeater.itemAt(index) : null
                    readonly property bool selected: index === root.currentIndex
                    width: grid.cellWidth
                    height: grid.cellHeight

                    Rectangle {
                        id: frame
                        x: Theme.pad
                        y: 4
                        width: parent.width - 2 * Theme.pad
                        height: Math.round(width * grid.ratio)
                        radius: Theme.radius
                        color: Theme.surface
                        border.width: card.selected || cardMouse.containsMouse ? 2 : 1
                        border.color: card.selected ? Theme.accent : cardMouse.containsMouse ? Theme.borderStrong : Theme.border
                        clip: true

                        // A página viva, reduzida. Na tela cheia a miniatura congela (sem custo).
                        ShaderEffectSource {
                            anchors.fill: parent
                            anchors.margins: frame.border.width
                            id: thumb
                            sourceItem: root.full ? null : card.view
                            hideSource: !root.full
                            // Sem captura a cada quadro (derruba os quadros da página, DEC-94): a aba
                            // aberta atualiza 4 vezes por segundo, as outras a cada 2 s.
                            live: false
                            visible: card.view !== null
                            Timer {
                                interval: card.selected ? 250 : 2000
                                repeat: true
                                triggeredOnStart: true
                                running: !root.full && root.visible && card.view !== null
                                onTriggered: thumb.scheduleUpdate()
                            }
                            textureSize: Qt.size(Math.max(1, Math.round(width * 2)), Math.max(1, Math.round(height * 2)))
                            smooth: true
                        }
                        Rectangle {
                            anchors.left: parent.left
                            anchors.bottom: parent.bottom
                            anchors.margins: 1
                            height: 2
                            width: card.view && card.view.loading ? (parent.width - 2) * card.view.loadProgress / 100 : 0
                            visible: width > 0
                            color: Theme.accent
                        }
                        MouseArea {
                            id: cardMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
                            onClicked: mouse => {
                                if (mouse.button === Qt.MiddleButton) {
                                    root.closeTab(card.index)
                                } else if (mouse.button === Qt.RightButton) {
                                    tabMenu.index = card.index
                                    tabMenu.popup()
                                } else {
                                    root.expand(card.index)
                                }
                            }
                        }
                        IconButton {
                            id: cardClose
                            anchors.top: parent.top
                            anchors.right: parent.right
                            anchors.margins: 6
                            visible: cardMouse.containsMouse || cardClose.hovered
                            implicitWidth: 26
                            implicitHeight: 26
                            iconSize: 14
                            iconName: "close"
                            tip: qsTr("Fechar aba")
                            onClicked: root.closeTab(card.index)
                        }
                    }
                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.top: frame.bottom
                        anchors.topMargin: 10
                        spacing: 6
                        Image {
                            width: 14
                            height: 14
                            anchors.verticalCenter: parent.verticalCenter
                            visible: status === Image.Ready
                            source: card.view ? card.view.icon : ""
                            sourceSize: Qt.size(28, 28)
                        }
                        Text {
                            width: Math.min(implicitWidth, frame.width - 20)
                            text: root.titleOf(card.view)
                            textFormat: Text.PlainText
                            color: card.selected ? Theme.text : Theme.secondary
                            font.pixelSize: Theme.fontBody
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }

    // --- As páginas: uma `WebEngineView` por aba --------------------------------------------
    // Moram aqui, atrás do painel (desenhadas só nas miniaturas), e mudam para a área da tela
    // cheia ao expandir. Trocar de lugar não recarrega a página.
    Item {
        id: surface
        objectName: "browserSurface"
        readonly property Item host: root.full && fullLoader.item ? fullLoader.item.pageArea : null
        parent: host ? host : root
        x: 0
        y: 0
        z: host ? 0 : -1
        width: host ? host.width : root.pageSize.width
        height: host ? host.height : root.pageSize.height
        enabled: host !== null

        Repeater {
            id: tabsRepeater
            model: tabs
            onItemAdded: root.views++
            onItemRemoved: root.views++
            delegate: WebEngineView {
                id: view
                required property int index
                required property string startUrl
                /// Pedido de permissão do site, à espera do dono.
                property var pending: null
                property bool crashed: false
                /// Para o agente (DEC-92): o alerta que a página abriu e ainda espera resposta, o
                /// aviso a mandar na próxima resposta e os arquivos para o próximo seletor de arquivo.
                property var pendingDialog: null
                property string dialogNote: ""
                property var pendingFiles: []
                property bool uploaded: false
                property alias mark: agentMarkBox

                anchors.fill: parent
                // No painel todas desenham (para as miniaturas); na tela cheia, só a aba aberta.
                visible: !surface.enabled || index === root.currentIndex
                profile: profile
                url: startUrl
                settings.localContentCanAccessFileUrls: false
                settings.localContentCanAccessRemoteUrls: false
                settings.fullScreenSupportEnabled: true

                onUrlChanged: root.save()
                onNavigationRequested: request => {
                    if (!root.allowed(request.url)) {
                        request.action = WebEngineNavigationRequest.IgnoreRequest
                        root.toast("Bloqueado: o navegador do zabot só abre http e https")
                    }
                }
                onNewWindowRequested: request => {
                    const opened = root.openTab("about:blank",
                                                request.destination !== WebEngineNewWindowRequest.InNewBackgroundTab)
                    opened.acceptAsNewWindow(request)
                }
                onPermissionRequested: permission => {
                    view.pending = permission
                }
                onFullScreenRequested: request => request.accept()
                onRenderProcessTerminated: (status, code) => {
                    if (status !== WebEngineView.NormalTerminationStatus)
                        view.crashed = true
                }
                onLoadingChanged: info => {
                    if (info.status === WebEngineView.LoadStartedStatus)
                        view.crashed = false
                }
                onFindTextFinished: result => {
                    if (fullLoader.item)
                        fullLoader.item.findResult(result)
                }
                onWindowCloseRequested: root.closeTab(view.index)
                // O agente escolheu arquivos (browser_act upload): o seletor não abre, recebe-os.
                onFileDialogRequested: request => {
                    if (view.pendingFiles.length === 0)
                        return
                    request.accepted = true
                    request.dialogAccept(view.pendingFiles)
                    view.pendingFiles = []
                    view.uploaded = true
                }
                // Com o agente agindo, alertas não travam a página esperando o dono: o aviso vai
                // para o agente, e confirmação/pergunta esperam a resposta dele (browser_act dialog).
                onJavaScriptDialogRequested: request => {
                    if (!root.agentActive || root.ownerControl)
                        return
                    request.accepted = true
                    const message = String(request.message).slice(0, 500)
                    if (request.type === JavaScriptDialogRequest.DialogTypeAlert) {
                        request.dialogAccept()
                        view.dialogNote = "A página mostrou um alerta (já fechado): " + message
                    } else if (request.type === JavaScriptDialogRequest.DialogTypeBeforeUnload) {
                        request.dialogAccept()
                    } else {
                        view.pendingDialog = request
                        view.dialogNote = "A página pergunta: " + message
                            + (request.type === JavaScriptDialogRequest.DialogTypePrompt ? " (pede um texto)" : "")
                            + ". Responda com browser_act action=dialog (accept true/false"
                            + (request.type === JavaScriptDialogRequest.DialogTypePrompt ? ", text" : "") + ")."
                    }
                }

                // Onde o agente vai agir: um contorno que some sozinho.
                Rectangle {
                    id: agentMarkBox
                    z: 20
                    visible: opacity > 0
                    opacity: 0
                    color: Theme.accentTint
                    border.width: 2
                    border.color: Theme.accent
                    radius: 4
                    function flash() {
                        markFade.stop()
                        opacity = 1
                        markFade.start()
                    }
                    SequentialAnimation {
                        id: markFade
                        PauseAnimation {
                            duration: 1400
                        }
                        NumberAnimation {
                            target: agentMarkBox
                            property: "opacity"
                            to: 0
                            duration: 400
                        }
                    }
                }

                // Aba vazia: um convite em vez da página em branco.
                Rectangle {
                    anchors.fill: parent
                    visible: String(view.url) === "about:blank" && !view.loading
                    color: Theme.bg
                    ColumnLayout {
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 2 * Theme.padLarge, 420)
                        spacing: Theme.gap
                        Icon {
                            Layout.alignment: Qt.AlignHCenter
                            name: "globe"
                            size: 32
                            color: Theme.muted
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            text: qsTr("Navegue sem sair do zabot")
                            color: Theme.text
                            font.pixelSize: Theme.fontTitle
                            font.weight: Font.DemiBold
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            text: qsTr("Cada agente tem o próprio navegador: logins e cookies ficam separados.")
                            color: Theme.muted
                            font.pixelSize: Theme.fontSmall
                        }
                    }
                }

                // A página travou.
                Rectangle {
                    anchors.fill: parent
                    visible: view.crashed
                    color: Theme.bg
                    ColumnLayout {
                        anchors.centerIn: parent
                        spacing: Theme.gap
                        Text {
                            textFormat: Text.PlainText
                            Layout.alignment: Qt.AlignHCenter
                            text: qsTr("A página parou de responder.")
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                        }
                        AppButton {
                            Layout.alignment: Qt.AlignHCenter
                            text: qsTr("Recarregar")
                            kind: "primary"
                            onClicked: view.reload()
                        }
                    }
                }

                // O site pede permissão (câmera, microfone, local...).
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    visible: view.pending !== null
                    implicitHeight: askRow.implicitHeight + 2 * Theme.gap
                    color: Theme.raised
                    border.width: 1
                    border.color: Theme.borderStrong
                    RowLayout {
                        id: askRow
                        anchors.fill: parent
                        anchors.margins: Theme.gap
                        spacing: Theme.gap
                        Icon {
                            name: "shield"
                            size: 16
                            color: Theme.warning
                        }
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: view.pending ? String(view.pending.origin).replace(/\/$/, "") + " quer " + root.permissionLabel(view.pending.permissionType) : ""
                            textFormat: Text.PlainText
                            color: Theme.text
                            font.pixelSize: Theme.fontSmall
                        }
                        AppButton {
                            text: qsTr("Negar")
                            kind: "ghost"
                            onClicked: {
                                view.pending.deny()
                                view.pending = null
                            }
                        }
                        AppButton {
                            text: qsTr("Permitir")
                            kind: "primary"
                            onClicked: {
                                view.pending.grant()
                                view.pending = null
                            }
                        }
                    }
                }
            }
        }
    }

    // --- Tela cheia ----------------------------------------------------------------------------
    // Carregada na primeira vez que expande e mantida (as páginas moram na área dela enquanto
    // está aberta). Cobre a janela inteira, por cima da conversa.
    Loader {
        id: fullLoader
        objectName: "browserFull"
        parent: root.Window.window ? root.Window.window.contentItem : root
        anchors.fill: parent
        z: 1000
        active: root.chromeLoaded
        visible: root.full
        sourceComponent: fullChrome
    }

    Component {
        id: fullChrome

        Rectangle {
            id: chrome
            property alias pageArea: pageArea
            color: Theme.frame

            function findResult(result) {
                findCount.text = result.numberOfMatches > 0 ? result.activeMatch + "/" + result.numberOfMatches : (findField.text !== "" ? "0" : "")
            }
            function openFinder() {
                finder.open()
            }
            function focusStart() {
                if (!visible)
                    return
                const url = root.current ? String(root.current.url) : ""
                if (url === "about:blank" || url === "")
                    address.forceActiveFocus()
                else if (root.current)
                    root.current.forceActiveFocus()
            }
            onVisibleChanged: if (visible) Qt.callLater(focusStart)
            Component.onCompleted: Qt.callLater(focusStart)

            // Nada da conversa por baixo recebe clique ou rolagem.
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
                hoverEnabled: true
                onWheel: wheel => wheel.accepted = true
            }

            // Os avisos do navegador (downloads, endereço bloqueado) aparecem aqui na tela cheia.
            Toast {
                id: chromeToast
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                anchors.topMargin: 104
            }
            Connections {
                target: root
                function onToast(message) {
                    if (root.full)
                        chromeToast.show(message)
                }
            }

            Shortcut {
                sequences: ["Ctrl+L", "F6"]
                enabled: root.full
                onActivated: {
                    address.forceActiveFocus()
                    address.selectAll()
                }
            }
            Shortcut {
                sequences: [StandardKey.Find]
                enabled: root.full
                onActivated: finder.open()
            }
            Shortcut {
                sequences: [StandardKey.Refresh]
                enabled: root.full && root.current !== null
                onActivated: root.current.reload()
            }

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                // Abas e "Voltar ao chat".
                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 46
                    Layout.leftMargin: Theme.gap
                    Layout.rightMargin: Theme.gap
                    spacing: 4

                    Flickable {
                        Layout.fillWidth: true
                        Layout.maximumWidth: tabRow.implicitWidth
                        implicitHeight: 34
                        contentWidth: tabRow.implicitWidth
                        clip: true
                        flickableDirection: Flickable.HorizontalFlick
                        boundsBehavior: Flickable.StopAtBounds
                        Row {
                            id: tabRow
                            spacing: 4
                            Repeater {
                                model: tabs
                                delegate: Rectangle {
                                    id: tab
                                    required property int index
                                    readonly property var view: root.views >= 0 ? tabsRepeater.itemAt(index) : null
                                    readonly property bool selected: index === root.currentIndex
                                    width: 200
                                    height: 34
                                    radius: Theme.radiusSmall
                                    color: selected ? Theme.raised : tabMouse.containsMouse ? Theme.hover : "transparent"
                                    MouseArea {
                                        id: tabMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
                                        onClicked: mouse => {
                                            if (mouse.button === Qt.MiddleButton) {
                                                root.closeTab(tab.index)
                                            } else if (mouse.button === Qt.RightButton) {
                                                tabMenu.index = tab.index
                                                tabMenu.popup()
                                            } else {
                                                root.selectTab(tab.index)
                                            }
                                        }
                                    }
                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 10
                                        anchors.rightMargin: 4
                                        spacing: 8
                                        // A aba é do agente: o ícone dele, apagado enquanto carrega (a barra de
                                        // progresso fica no endereço; nada gira, DEC-94).
                                        Item {
                                            implicitWidth: 16
                                            implicitHeight: 16
                                            Avatar {
                                                anchors.fill: parent
                                                opacity: tab.view !== null && tab.view.loading ? 0.45 : 1
                                                size: 16
                                                icon: root.bot.icon || "flabot"
                                                color: root.bot.color || ""
                                            }
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: root.titleOf(tab.view)
                                            textFormat: Text.PlainText
                                            color: tab.selected ? Theme.text : Theme.muted
                                            font.pixelSize: Theme.fontBody
                                            elide: Text.ElideRight
                                        }
                                        IconButton {
                                            id: tabClose
                                            visible: tab.selected || tabMouse.containsMouse || tabClose.hovered
                                            implicitWidth: 24
                                            implicitHeight: 24
                                            iconSize: 13
                                            iconName: "close"
                                            tip: qsTr("Fechar aba (Ctrl+W)")
                                            onClicked: root.closeTab(tab.index)
                                        }
                                    }
                                }
                            }
                        }
                    }
                    IconButton {
                        iconName: "plus"
                        tip: qsTr("Nova aba (Ctrl+T)")
                        onClicked: root.openTab(root.homeUrl)
                    }
                    Item {
                        Layout.fillWidth: true
                    }
                    AbstractButton {
                        id: backToChat
                        objectName: "backToChat"
                        implicitHeight: 34
                        implicitWidth: backRow.implicitWidth + leftPadding + rightPadding
                        leftPadding: 14
                        rightPadding: 16
                        hoverEnabled: true
                        onClicked: root.full = false
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Voltar ao chat (F11)")
                        ToolTip.delay: 600
                        background: Rectangle {
                            radius: 17
                            color: backToChat.down ? Theme.pressed : backToChat.hovered ? Theme.hover : Theme.raised
                            border.width: 1
                            border.color: Theme.border
                        }
                        contentItem: Item {
                            Row {
                                id: backRow
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 8
                                Icon {
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "back"
                                    size: 16
                                    color: Theme.text
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: qsTr("Voltar ao chat")
                                    color: Theme.text
                                    font.pixelSize: Theme.fontBody
                                    font.weight: Font.DemiBold
                                }
                            }
                        }
                    }
                }

                // Barra de navegação.
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 48
                    color: Theme.bg
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: Theme.gap
                        anchors.rightMargin: Theme.gap
                        spacing: 2

                        IconButton {
                            iconName: "back"
                            tip: qsTr("Voltar")
                            enabled: root.current !== null && root.current.canGoBack
                            onClicked: root.current.goBack()
                        }
                        IconButton {
                            iconName: "back"
                            rotation: 180
                            tip: qsTr("Avançar")
                            enabled: root.current !== null && root.current.canGoForward
                            onClicked: root.current.goForward()
                        }
                        IconButton {
                            iconName: root.current && root.current.loading ? "close" : "refresh"
                            tip: root.current && root.current.loading ? "Parar" : "Recarregar (F5)"
                            enabled: root.current !== null
                            onClicked: root.current.loading ? root.current.stop() : root.current.reload()
                        }
                        AppTextField {
                            id: address
                            Layout.fillWidth: true
                            Layout.leftMargin: 4
                            implicitHeight: 36
                            leftPadding: 36
                            font.pixelSize: Theme.fontBody
                            placeholderText: qsTr("Pesquise no Google ou digite um endereço")
                            selectByMouse: true
                            onAccepted: root.go(text)
                            onActiveFocusChanged: if (activeFocus) Qt.callLater(selectAll)
                            Keys.onEscapePressed: {
                                text = root.current ? root.display(root.current.url) : ""
                                if (root.current)
                                    root.current.forceActiveFocus()
                            }
                            // O endereço acompanha a aba aberta, sem atrapalhar quem está digitando.
                            function sync() {
                                if (!activeFocus)
                                    text = root.current ? root.display(root.current.url) : ""
                            }
                            Component.onCompleted: sync()
                            Connections {
                                target: root.current
                                function onUrlChanged() {
                                    address.sync()
                                }
                            }
                            Connections {
                                target: root
                                function onCurrentChanged() {
                                    address.text = root.current ? root.display(root.current.url) : ""
                                }
                            }
                            Item {
                                x: 12
                                anchors.verticalCenter: parent.verticalCenter
                                width: 16
                                height: 16
                                Image {
                                    anchors.fill: parent
                                    visible: status === Image.Ready
                                    source: root.current ? root.current.icon : ""
                                    sourceSize: Qt.size(32, 32)
                                }
                                Icon {
                                    anchors.centerIn: parent
                                    visible: !root.current || String(root.current.icon) === ""
                                    name: "search"
                                    size: 14
                                    color: Theme.muted
                                }
                            }
                        }
                        IconButton {
                            id: actionsButton
                            iconName: "more"
                            tip: qsTr("Ações da página")
                            onClicked: pageMenu.popup(actionsButton, 0, actionsButton.height)
                        }
                    }
                    // Progresso do carregamento.
                    Rectangle {
                        anchors.left: parent.left
                        anchors.bottom: parent.bottom
                        height: 2
                        width: root.current && root.current.loading ? parent.width * root.current.loadProgress / 100 : 0
                        visible: width > 0
                        color: Theme.accent
                    }
                }

                // Busca na página.
                Rectangle {
                    id: finder
                    Layout.fillWidth: true
                    Layout.preferredHeight: 44
                    visible: false
                    color: Theme.bg
                    function open() {
                        visible = true
                        findField.forceActiveFocus()
                        findField.selectAll()
                    }
                    function close() {
                        visible = false
                        if (root.current) {
                            root.current.findText("")
                            root.current.forceActiveFocus()
                        }
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: Theme.gap
                        anchors.rightMargin: Theme.gap
                        anchors.bottomMargin: 6
                        spacing: 4
                        AppTextField {
                            id: findField
                            Layout.fillWidth: true
                            implicitHeight: 34
                            font.pixelSize: Theme.fontBody
                            placeholderText: qsTr("Buscar na página")
                            onTextChanged: if (root.current) root.current.findText(text)
                            onAccepted: if (root.current) root.current.findText(text)
                            Keys.onEscapePressed: finder.close()
                        }
                        Text {
                            textFormat: Text.PlainText
                            id: findCount
                            color: Theme.muted
                            font.pixelSize: Theme.fontSmall
                        }
                        IconButton {
                            iconName: "chevron-down"
                            rotation: 180
                            tip: qsTr("Anterior")
                            onClicked: if (root.current) root.current.findText(findField.text, WebEngineView.FindBackward)
                        }
                        IconButton {
                            iconName: "chevron-down"
                            tip: qsTr("Próxima")
                            onClicked: if (root.current) root.current.findText(findField.text)
                        }
                        IconButton {
                            iconName: "close"
                            tip: qsTr("Fechar busca (Esc)")
                            onClicked: finder.close()
                        }
                    }
                }

                // A página (as views vêm para cá) e, por cima, a conversa com o agente.
                Item {
                    id: pageArea
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    onWidthChanged: if (width > 0 && height > 0) root.pageSize = Qt.size(width, height)
                    onHeightChanged: if (width > 0 && height > 0) root.pageSize = Qt.size(width, height)

                    // O agente está mexendo: a página ganha uma borda da cor do destaque.
                    Rectangle {
                        anchors.fill: parent
                        z: 9
                        color: "transparent"
                        border.width: 3
                        border.color: Theme.accent
                        opacity: root.agentActive ? 0.9 : 0
                        visible: opacity > 0
                        Behavior on opacity {
                            NumberAnimation {
                                duration: 250
                            }
                        }
                    }

                    BrowserChatDock {
                        z: 10
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 14
                        width: Math.min(820, parent.width - 48)
                        bot: root.bot
                        shown: root.full
                        agentStatus: root.agentStatus
                        agentActive: root.agentActive
                        ownerControl: root.ownerControl
                        onTakeOver: root.takeOver()
                        onHandBack: root.handBack()
                    }
                }
            }
        }
    }

    function permissionLabel(type) {
        // A enumeração é acessível com ou sem o nome do tipo, conforme a versão do Qt.
        const kinds = WebEnginePermission.PermissionType !== undefined ? WebEnginePermission.PermissionType : WebEnginePermission
        const labels = [
            [kinds.MediaAudioCapture, "usar o microfone"],
            [kinds.MediaVideoCapture, "usar a câmera"],
            [kinds.MediaAudioVideoCapture, "usar a câmera e o microfone"],
            [kinds.DesktopVideoCapture, "ver a sua tela"],
            [kinds.DesktopAudioVideoCapture, "ver a sua tela"],
            [kinds.Geolocation, "saber a sua localização"],
            [kinds.Notifications, "mostrar notificações"],
            [kinds.ClipboardReadWrite, "ler a área de transferência"],
            [kinds.LocalFontsAccess, "ver as fontes instaladas"],
            [kinds.MouseLock, "prender o ponteiro do mouse"]
        ]
        for (const [kind, label] of labels) {
            if (kind !== undefined && kind === type)
                return label
        }
        return "um acesso especial"
    }

    AppMenu {
        id: tabMenu
        property int index: -1
        AppMenuItem {
            text: root.full ? "Abrir esta aba" : "Abrir em tela cheia"
            iconName: "expand"
            onTriggered: root.expand(tabMenu.index)
        }
        AppMenuItem {
            text: qsTr("Nova aba à direita")
            iconName: "plus"
            onTriggered: {
                tabs.insert(tabMenu.index + 1, { startUrl: root.homeUrl })
                root.selectTab(tabMenu.index + 1)
            }
        }
        AppMenuItem {
            text: qsTr("Duplicar")
            iconName: "copy"
            onTriggered: {
                const view = tabsRepeater.itemAt(tabMenu.index)
                root.openTab(view ? String(view.url) : root.homeUrl)
            }
        }
        AppMenuSeparator {}
        AppMenuItem {
            text: qsTr("Fechar")
            iconName: "close"
            onTriggered: root.closeTab(tabMenu.index)
        }
        AppMenuItem {
            text: qsTr("Fechar as outras")
            enabled: tabs.count > 1
            onTriggered: root.closeOthers(tabMenu.index)
        }
        AppMenuItem {
            text: qsTr("Reabrir aba fechada")
            hint: qsTr("Ctrl+Shift+T")
            enabled: root.closed.length > 0
            onTriggered: root.reopenClosed()
        }
    }

    AppMenu {
        id: compactMenu
        AppMenuItem {
            text: qsTr("Nova aba")
            iconName: "plus"
            hint: qsTr("Ctrl+T")
            onTriggered: root.openTab(root.homeUrl)
        }
        AppMenuItem {
            text: qsTr("Reabrir aba fechada")
            hint: qsTr("Ctrl+Shift+T")
            enabled: root.closed.length > 0
            onTriggered: root.reopenClosed()
        }
        AppMenuItem {
            text: qsTr("Fechar todas as abas")
            iconName: "close"
            onTriggered: root.closeAll()
        }
        AppMenuSeparator {}
        AppMenuItem {
            text: qsTr("Abrir a pasta de downloads")
            iconName: "folder"
            onTriggered: Actions.openFolder(root.workdir + "/Downloads")
        }
    }

    AppMenu {
        id: pageMenu
        AppMenuItem {
            text: qsTr("Buscar na página")
            hint: qsTr("Ctrl+F")
            iconName: "search"
            onTriggered: if (fullLoader.item) fullLoader.item.openFinder()
        }
        AppMenuItem {
            text: qsTr("Página inicial")
            iconName: "globe"
            enabled: root.current !== null
            onTriggered: root.current.url = root.homeUrl
        }
        AppMenuItem {
            text: qsTr("Copiar endereço")
            iconName: "copy"
            enabled: root.current !== null && root.display(root.current.url) !== ""
            onTriggered: Actions.copy(String(root.current.url))
        }
        AppMenuItem {
            text: qsTr("Abrir no navegador do sistema")
            iconName: "external"
            enabled: root.current !== null && /^https?:/.test(String(root.current.url))
            onTriggered: Actions.openWeb(String(root.current.url))
        }
        AppMenuSeparator {}
        AppMenuItem {
            text: qsTr("Aumentar o zoom")
            hint: root.current ? Math.round(root.current.zoomFactor * 100) + "%" : ""
            enabled: root.current !== null
            onTriggered: root.current.zoomFactor = Math.min(3, root.current.zoomFactor + 0.1)
        }
        AppMenuItem {
            text: qsTr("Diminuir o zoom")
            enabled: root.current !== null
            onTriggered: root.current.zoomFactor = Math.max(0.3, root.current.zoomFactor - 0.1)
        }
        AppMenuItem {
            text: qsTr("Zoom normal")
            enabled: root.current !== null && root.current.zoomFactor !== 1
            onTriggered: root.current.zoomFactor = 1
        }
        AppMenuSeparator {}
        AppMenuItem {
            text: qsTr("Abrir a pasta de downloads")
            iconName: "folder"
            onTriggered: Actions.openFolder(root.workdir + "/Downloads")
        }
    }
}
