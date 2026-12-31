import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Accounts: GitHub, those of this computer, and the spaces, where an agent signs in with a second login.
ScrollView {
    id: root
    contentWidth: availableWidth
    clip: true
    /// {"<space>|<agent>": true | false | null}: signed in, not signed in, or the agent does not say.
    property var signedIn: ({})

    function check(space, agent) {
        Dev.call(root, "spaces/status", { space_id: space, agent: agent }, (ok, r, why) => {
            const next = Object.assign({}, signedIn)
            next[space + "|" + agent] = ok && r.known ? r.signed_in === true : null
            signedIn = next
        })
    }
    function checkAll() {
        if (!visible)
            return
        for (const a of Dev.agents.filter(a => a.installed && a.separation !== "home"))
            check("", a.agent)
        for (const s of Dev.spaces) {
            for (const a of s.accounts)
                check(s.space_id, a.agent)
        }
    }
    function login(space, spaceName, agent, title, action) {
        loginDialog.start(space, spaceName, agent, title, action)
    }
    // The first space without an account of this agent, or a new one.
    function adopt(account) {
        const add = space => Dev.call(root, "spaces/add_account", { space_id: space, agent: account.agent, dir: account.dir }, (ok, r, why) => {
            if (ok)
                checkAll()
            else
                Dev.failed(why)
        })
        const free = Dev.spaces.find(s => !s.accounts.some(a => a.agent === account.agent))
        if (free) {
            add(free.space_id)
            return
        }
        const base = account.old ? qsTr("Zabot anterior") : qsTr("Outra conta")
        let name = base
        for (let n = 2; Dev.spaces.some(s => s.name === name); ++n)
            name = base + " " + n
        Dev.call(root, "spaces/create", { name: name }, (ok, r, why) => ok ? add(r.space_id) : Dev.failed(why))
    }
    onVisibleChanged: checkAll()
    Component.onCompleted: checkAll()

    // The owner types the password in the agent's own terminal: Zabot never sees it.
    DevDialog {
        id: loginDialog
        property string space
        property string agent
        property string line
        property int turn: 0
        wide: 820
        function start(spaceId, spaceName, agentId, title, action) {
            space = spaceId
            agent = agentId
            line = Dev.loginCommand(spaceId, agentId, action)
            turn += 1
            heading = (action === "logout" ? qsTr("Sair do %1") : qsTr("Entrar no %1")).arg(title)
            subtitle = (spaceName === "" ? qsTr("Conta deste computador.") : qsTr("Espaço “%1”.").arg(spaceName)) + " "
                     + qsTr("Siga as instruções do agente no terminal e feche esta janela no fim.")
            open()
        }
        onClosed: {
            loginTerminal.closeAll()
            root.check(space, agent)
        }
        DevTerminal {
            id: loginTerminal
            Layout.fillWidth: true
            Layout.preferredHeight: 420
            visible: loginDialog.opened
            key: "dev-login:" + loginDialog.turn
            folder: loginDialog.opened ? "/tmp" : ""
            command: "clear; " + loginDialog.line
        }
    }
    DevDialog {
        id: githubDialog
        property string code: ""
        property string url: ""
        wide: 440
        heading: qsTr("Conectar conta do GitHub")
        subtitle: qsTr("Abra a página do GitHub, entre com a conta que você quer conectar e digite este código.")
        function start() {
            code = ""
            open()
            Dev.call(root, "github/login", {}, (ok, r, why) => {
                if (ok) {
                    code = r.code || ""
                    url = r.url || ""
                } else {
                    close()
                    Dev.failed(why)
                }
            })
        }
        Text {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: githubDialog.code === "" ? "…" : githubDialog.code
            color: Theme.text
            font.family: Theme.mono
            font.pixelSize: Theme.fontHero
        }
        AppButton {
            Layout.alignment: Qt.AlignHCenter
            kind: "primary"
            enabled: githubDialog.code !== ""
            text: qsTr("Copiar o código e abrir o GitHub")
            onClicked: {
                Actions.copy(githubDialog.code)
                Actions.openWeb(githubDialog.url)
            }
        }
        Connections {
            target: Dev
            function onEvent(type, sessionId, payload) {
                if (type !== "dev.github_accounts" || !githubDialog.opened)
                    return
                githubDialog.close()
                if (payload.error)
                    Dev.failed(payload.error)
            }
        }
    }
    ConfirmDialog {
        id: removeDialog
        heading: qsTr("Remover o espaço %1?").arg(payload ? payload.name : "")
        message: qsTr("O espaço sai do Zabot. As pastas de login continuam no computador até você apagar.")
        confirmText: qsTr("Remover")
        destructive: true
        onConfirmed: data => Dev.call(root, "spaces/remove", { space_id: data.space_id })
    }

    component AccountRow: RowLayout {
        id: account
        property string space: ""
        property string spaceName: ""
        property string agent
        property string title
        property string note: ""
        readonly property var state: root.signedIn[space + "|" + agent]
        Layout.fillWidth: true
        spacing: 10
        ProviderLogo {
            agent: account.agent
            size: 20
        }
        Text {
            text: account.title
            color: Theme.text
            font.pixelSize: Theme.fontBody
        }
        Text {
            Layout.fillWidth: true
            text: account.note
            color: Theme.faint
            font.pixelSize: Theme.fontCaption
            elide: Text.ElideRight
        }
        Chip {
            visible: account.state === true || account.state === false
            text: account.state ? qsTr("Conectada") : qsTr("Sem login")
            tone: account.state ? "good" : "warn"
        }
        AppButton {
            implicitHeight: 32
            leftPadding: 14
            rightPadding: 14
            font.pixelSize: Theme.fontSmall
            kind: account.state === false ? "primary" : "secondary"
            text: account.state === true ? qsTr("Trocar login") : qsTr("Entrar")
            onClicked: root.login(account.space, account.spaceName, account.agent, account.title, "login")
        }
    }
    component Card: Rectangle {
        default property alias content: cardColumn.data
        Layout.fillWidth: true
        implicitHeight: cardColumn.implicitHeight + 32
        radius: Theme.radius
        color: Theme.surface
        border.width: 1
        border.color: Theme.border
        ColumnLayout {
            id: cardColumn
            x: 16
            y: 16
            width: parent.width - 32
            spacing: 12
        }
    }

    ColumnLayout {
        x: Math.max(24, (root.availableWidth - width) / 2)
        width: Math.min(820, root.availableWidth - 48)
        spacing: 14
        PageHeader {
            Layout.fillWidth: true
            Layout.topMargin: 26
            heading: qsTr("Contas e espaços")
            subtitle: qsTr("Um espaço guarda um segundo login do mesmo agente, separado do login deste computador. Depois, escolha a conta de cada papel na Equipe.")
        }

        SectionLabel {
            text: qsTr("GitHub")
        }
        Card {
            Text {
                Layout.fillWidth: true
                visible: Dev.github.installed === false
                wrapMode: Text.Wrap
                text: qsTr("O programa gh, do GitHub, não está instalado. No terminal: sudo apt install gh")
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
            }
            Repeater {
                model: Dev.github.accounts || []
                RowLayout {
                    id: hub
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 10
                    Icon {
                        name: "branch"
                        color: Theme.muted
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: hub.modelData.account
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                    }
                    Chip {
                        text: hub.modelData.active ? qsTr("Padrão") : qsTr("Conectada")
                        tone: "good"
                    }
                }
            }
            AppButton {
                visible: Dev.github.installed === true
                implicitHeight: 34
                iconName: "plus"
                text: qsTr("Conectar conta")
                onClicked: githubDialog.start()
            }
        }

        SectionLabel {
            text: qsTr("Este computador")
        }
        Card {
            Repeater {
                model: Dev.agents.filter(a => a.installed)
                AccountRow {
                    required property var modelData
                    agent: modelData.agent
                    title: modelData.title
                    visible: modelData.separation !== "home"
                    note: modelData.separation === "single" ? qsTr("só uma conta por computador") : ""
                }
            }
            Text {
                Layout.fillWidth: true
                visible: Dev.agents.some(a => a.installed && a.separation === "home")
                wrapMode: Text.Wrap
                text: qsTr("O login do Antigravity deste computador fica no chaveiro do sistema, que os agentes não alcançam. Para usar o Antigravity no modo dev, entre com a sua conta em um espaço.")
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
            }
        }

        SectionLabel {
            text: qsTr("Espaços")
        }
        Repeater {
            model: Dev.spaces
            Card {
                id: space
                required property var modelData
                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: space.modelData.name
                        color: Theme.text
                        font.pixelSize: Theme.fontTitle
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                    IconButton {
                        iconName: "trash"
                        tip: qsTr("Remover espaço")
                        onClicked: removeDialog.ask(space.modelData)
                    }
                }
                Repeater {
                    model: space.modelData.accounts
                    AccountRow {
                        required property var modelData
                        space: modelData.space_id
                        spaceName: space.modelData.name
                        agent: modelData.agent
                        title: modelData.title
                    }
                }
                AppComboBox {
                    id: agentPicker
                    readonly property var free: Dev.agents.filter(a => a.installed && a.separation !== "single"
                                                                  && !space.modelData.accounts.some(x => x.agent === a.agent))
                    visible: free.length > 0
                    implicitWidth: 240
                    emptyText: qsTr("Adicionar conta de…")
                    items: free.map(a => ({ id: a.agent, name: a.title }))
                    onPicked: id => {
                        if (id === "")
                            return
                        const chosen = Dev.agents.find(a => a.agent === id)
                        Dev.call(root, "spaces/add_account", { space_id: space.modelData.space_id, agent: id }, (ok, r, why) => {
                            if (ok)
                                root.login(space.modelData.space_id, space.modelData.name, id, chosen.title, "login")
                            else
                                Dev.failed(why)
                        })
                    }
                }
            }
        }
        Card {
            visible: Dev.foundAccounts.length > 0
            Text {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Estas contas já estão conectadas em outra tela do Zabot. Elas podem virar um espaço sem entrar de novo.")
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
            }
            Repeater {
                model: Dev.foundAccounts
                RowLayout {
                    id: found
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 10
                    ProviderLogo {
                        agent: found.modelData.agent
                        size: 20
                    }
                    Text {
                        text: found.modelData.title
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                    }
                    Text {
                        Layout.fillWidth: true
                        text: found.modelData.old ? qsTr("do Zabot anterior") : qsTr("da tela de provedores")
                        color: Theme.faint
                        font.pixelSize: Theme.fontCaption
                    }
                    AppButton {
                        implicitHeight: 32
                        leftPadding: 14
                        rightPadding: 14
                        font.pixelSize: Theme.fontSmall
                        text: qsTr("Usar em um espaço")
                        onClicked: root.adopt(found.modelData)
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            AppTextField {
                id: nameField
                Layout.fillWidth: true
                placeholderText: qsTr("Nome do novo espaço, por exemplo: Trabalho")
                onAccepted: createButton.clicked()
            }
            AppButton {
                id: createButton
                kind: "primary"
                enabled: nameField.text.trim() !== ""
                text: qsTr("Criar espaço")
                onClicked: Dev.call(root, "spaces/create", { name: nameField.text.trim() }, (ok, r, why) => {
                    if (ok)
                        nameField.text = ""
                    else
                        Dev.failed(why)
                })
            }
        }
        Item {
            implicitHeight: 24
        }
    }
}
