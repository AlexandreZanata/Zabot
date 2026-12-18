import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "../usage/UsageText.js" as UsageText

// Contas de um provedor (DEC-114, DEC-227, DEC-229): o cabeçalho com a marca, o cartão "Contas"
// com o padrão do sistema, a busca, uma linha por conta isolada (e-mail, plataforma,
// organização e plano lidos pela consulta de uso) e, no fim, o interruptor da consulta de uso.
// Clicar numa linha, ou no botão "Usar" dela, a torna a conta ativa (a padrão das conversas
// novas).
ColumnLayout {
    id: root
    property var info: ({})
    /// Alguma ação começou: quem mostra o erro limpa o anterior.
    signal acted

    property int accountsRev: 0
    property int loginRev: 0
    property string loginShown: ""
    property bool adding: false
    property string query: ""

    readonly property string agent: info.id || ""
    readonly property string name: info.name || ""
    readonly property bool supported: Setup.accountsSupported(agent)
    readonly property string loginKind: Setup.loginKind(agent)
    readonly property string platform: Usage.platform
    readonly property var accounts: {
        accountsRev
        return Setup.accounts(agent)
    }
    readonly property var systemAccount: accounts.find(a => a.system) || null
    readonly property var isolated: accounts.filter(a => !a.system)
    /// As leituras de uso por conta (e-mail, organização, plano, verificada).
    readonly property var usageProvider: {
        Usage.providers
        return Usage.provider(agent)
    }
    readonly property bool hasUsage: usageProvider.agent !== undefined
    readonly property bool usageOn: {
        Usage.providers
        return Usage.enabled(agent)
    }
    readonly property var shown: isolated.filter(a => matches(a))

    function usageOf(id) {
        const list = usageProvider.accounts || []
        for (let i = 0; i < list.length; ++i) {
            if (list[i].id === id)
                return list[i]
        }
        return ({})
    }
    function emailOf(account) {
        const u = usageOf(account.id)
        return u.email ? u.email : ""
    }
    function matches(account) {
        const q = query.trim().toLowerCase()
        if (q === "")
            return true
        const u = usageOf(account.id)
        return [account.label, u.email || "", u.organization || "", u.plan || ""]
            .some(s => s.toLowerCase().indexOf(q) >= 0)
    }
    function verify() {
        Setup.refreshAccounts(agent)
        Usage.refreshProvider(agent)
    }

    spacing: Theme.gap

    Connections {
        target: Setup
        function onAccountsChanged(agent) {
            if (agent === root.agent)
                root.accountsRev++
        }
        function onLoginChanged(id) {
            root.loginRev++
        }
    }

    // --- Cabeçalho ------------------------------------------------------------------------------
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: Theme.gap
        spacing: 10
        ProviderLogo {
            agent: root.agent
            size: 22
        }
        Text {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: root.name
            color: Theme.text
            font.pixelSize: Theme.fontHeading
            font.weight: Font.Bold
            elide: Text.ElideRight
        }
    }
    Text {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: Theme.muted
        font.pixelSize: Theme.fontBody
        text: root.supported
              ? qsTr("Opcional. O zabot usa o seu login normal do %1; adicione contas só se quiser alternar rapidamente entre elas. Trocar a conta não muda as conversas já abertas.").arg(root.name)
              : qsTr("O zabot usa a conta em que o %1 já está conectado neste computador; ainda não sabe separar outras contas dele.").arg(root.name)
    }

    // --- Cartão "Contas" ------------------------------------------------------------------------
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: card.implicitHeight + 2 * Theme.pad
        radius: Theme.radius
        color: Theme.sheet
        border.width: 1
        border.color: Theme.border

        ColumnLayout {
            id: card
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Theme.pad
            spacing: Theme.gap

            // Título, plataforma e "+ Adicionar Conta".
            RowLayout {
                Layout.fillWidth: true
                visible: root.supported
                spacing: Theme.gap
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("Contas")
                        color: Theme.text
                        font.pixelSize: Theme.fontTitle
                        font.weight: Font.DemiBold
                    }
                    Text {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: qsTr("Mostrando contas de %1. Novas contas são adicionadas ali.").arg(root.platform)
                        color: Theme.muted
                        font.pixelSize: Theme.fontSmall
                    }
                }
                AppButton {
                    kind: "secondary"
                    implicitHeight: 32
                    leftPadding: 12
                    rightPadding: 14
                    font.pixelSize: Theme.fontBody
                    iconName: "plus"
                    text: qsTr("Adicionar Conta")
                    onClicked: {
                        root.adding = !root.adding
                        if (root.adding)
                            newLabel.forceActiveFocus()
                    }
                }
            }

            // Nome da nova conta.
            RowLayout {
                Layout.fillWidth: true
                visible: root.supported && root.adding
                spacing: Theme.gap
                AppTextField {
                    id: newLabel
                    Layout.fillWidth: true
                    implicitHeight: 34
                    font.pixelSize: Theme.fontBody
                    maximumLength: 60
                    placeholderText: qsTr("Nome da nova conta (ex.: Trabalho)")
                    onAccepted: addAccount.clicked()
                    Keys.onEscapePressed: root.adding = false
                }
                AppButton {
                    id: addAccount
                    implicitHeight: 34
                    text: qsTr("Adicionar")
                    enabled: newLabel.text.trim() !== ""
                    onClicked: {
                        root.acted()
                        Setup.createAccount(root.agent, newLabel.text)
                        newLabel.text = ""
                        root.adding = false
                    }
                }
                AppButton {
                    kind: "ghost"
                    implicitHeight: 34
                    text: qsTr("Cancelar")
                    onClicked: {
                        newLabel.text = ""
                        root.adding = false
                    }
                }
            }

            // Padrão do sistema.
            AbstractButton {
                id: systemItem
                Layout.fillWidth: true
                visible: root.supported && root.systemAccount !== null
                readonly property bool current: root.systemAccount !== null && root.systemAccount.isDefault === true
                readonly property string email: root.systemAccount !== null ? root.emailOf(root.systemAccount) : ""
                implicitHeight: systemColumn.implicitHeight + 20
                hoverEnabled: true
                Accessible.name: systemTitle.text + (current ? ", ativa" : "")
                onClicked: {
                    if (!current) {
                        root.acted()
                        Setup.setDefaultAccount(root.agent, root.systemAccount.id)
                    }
                }
                background: Rectangle {
                    radius: Theme.radiusSmall
                    color: systemItem.current ? Theme.accentTint : systemItem.hovered ? Theme.hover : Theme.surface
                    border.width: 1
                    border.color: systemItem.current ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.45)
                                                     : Theme.border
                }
                contentItem: RowLayout {
                    spacing: Theme.gap
                    ColumnLayout {
                        id: systemColumn
                        Layout.fillWidth: true
                        Layout.leftMargin: Theme.pad
                        spacing: 2
                        Text {
                            id: systemTitle
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: systemItem.email !== "" ? qsTr("Padrão do sistema: %1").arg(systemItem.email)
                                                          : qsTr("Padrão do sistema")
                            color: Theme.text
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.DemiBold
                            elide: Text.ElideMiddle
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            text: qsTr("Use seu login atual do %1 em %2.").arg(root.name).arg(root.platform)
                            color: Theme.muted
                            font.pixelSize: Theme.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                    ActiveBadge {
                        Layout.rightMargin: Theme.pad
                        visible: systemItem.current
                    }
                    AppButton {
                        Layout.rightMargin: Theme.pad
                        visible: !systemItem.current
                        kind: "secondary"
                        implicitHeight: 30
                        leftPadding: 10
                        rightPadding: 12
                        font.pixelSize: Theme.fontSmall
                        iconName: "swap"
                        text: qsTr("Usar")
                        Accessible.name: qsTr("Usar o padrão do sistema")
                        onClicked: systemItem.clicked()
                    }
                }
            }

            // Busca.
            Rectangle {
                Layout.fillWidth: true
                visible: root.supported && root.isolated.length > 0
                implicitHeight: 34
                radius: Theme.radiusSmall
                color: Theme.surface
                border.width: 1
                border.color: searchField.activeFocus ? Theme.faint : Theme.border
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 8
                    Icon {
                        name: "search"
                        size: 15
                        color: Theme.muted
                    }
                    TextField {
                        id: searchField
                        Layout.fillWidth: true
                        placeholderText: qsTr("Buscar contas…")
                        placeholderTextColor: Theme.placeholder
                        color: Theme.text
                        font.pixelSize: Theme.fontBody
                        selectionColor: Theme.accent
                        selectedTextColor: Theme.accentText
                        background: null
                        padding: 0
                        onTextChanged: root.query = text
                        Keys.onEscapePressed: text = ""
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: root.query.trim() === "" ? String(root.isolated.length)
                            : qsTr("%1 de %2").arg(root.shown.length).arg(root.isolated.length)
                        color: Theme.faint
                        font.pixelSize: Theme.fontCaption
                        font.features: ({ "tnum": 1 })
                    }
                }
            }

            // Uma linha por conta isolada.
            Repeater {
                model: root.supported ? root.shown : []
                ColumnLayout {
                    id: accountRow
                    required property var modelData
                    readonly property var usage: root.usageOf(modelData.id)
                    readonly property string email: usage.email ? usage.email : ""
                    readonly property var login: {
                        root.accountsRev
                        root.loginRev
                        return Setup.loginState(modelData.id)
                    }
                    readonly property string detail: {
                        const parts = []
                        if (email !== "" && modelData.label !== email)
                            parts.push(modelData.label)
                        const who = UsageText.identity(usage.organization || "", usage.plan || "")
                        if (who !== "")
                            parts.push(who)
                        if (parts.length === 0)
                            parts.push(modelData.loggedIn ? "Conectada" : "Sem login")
                        return parts.join(" · ")
                    }
                    Layout.fillWidth: true
                    spacing: 6

                    AbstractButton {
                        id: rowButton
                        Layout.fillWidth: true
                        implicitHeight: 54
                        hoverEnabled: true
                        Accessible.name: titleText.text + (accountRow.modelData.isDefault ? ", ativa" : "")
                        Accessible.description: accountRow.detail
                        onClicked: {
                            if (!accountRow.modelData.isDefault) {
                                root.acted()
                                Setup.setDefaultAccount(root.agent, accountRow.modelData.id)
                            }
                        }
                        background: Rectangle {
                            radius: Theme.radiusSmall
                            color: accountRow.modelData.isDefault ? Theme.accentTint
                                 : rowButton.hovered ? Theme.hover : "transparent"
                        }
                        contentItem: RowLayout {
                            spacing: Theme.gap
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.leftMargin: 10
                                spacing: 2
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    Text {
                                        id: titleText
                                        Layout.maximumWidth: rowButton.width * 0.5
                                        textFormat: Text.PlainText
                                        text: accountRow.email !== "" ? accountRow.email : accountRow.modelData.label
                                        color: Theme.text
                                        font.pixelSize: Theme.fontBody
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideMiddle
                                    }
                                    Chip {
                                        text: root.platform
                                    }
                                    Chip {
                                        visible: !accountRow.modelData.loggedIn
                                        tone: "warn"
                                        text: qsTr("sem login")
                                    }
                                    Item {
                                        Layout.fillWidth: true
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    textFormat: Text.PlainText
                                    text: accountRow.detail
                                    color: Theme.muted
                                    font.pixelSize: Theme.fontSmall
                                    elide: Text.ElideRight
                                }
                            }
                            ActiveBadge {
                                visible: accountRow.modelData.isDefault
                            }
                            AppButton {
                                visible: !accountRow.modelData.isDefault && accountRow.modelData.loggedIn
                                kind: "secondary"
                                implicitHeight: 30
                                leftPadding: 10
                                rightPadding: 12
                                font.pixelSize: Theme.fontSmall
                                iconName: "swap"
                                text: qsTr("Usar")
                                Accessible.name: qsTr("Usar a conta %1").arg(titleText.text)
                                onClicked: rowButton.clicked()
                            }
                            AppButton {
                                visible: !accountRow.login.active
                                         && (!accountRow.modelData.loggedIn || root.loginShown === accountRow.modelData.id)
                                kind: accountRow.modelData.loggedIn ? "ghost" : "secondary"
                                implicitHeight: 30
                                leftPadding: 12
                                rightPadding: 12
                                font.pixelSize: Theme.fontSmall
                                text: root.loginKind === "command" ? (accountRow.modelData.loggedIn ? "Entrar de novo" : "Entrar")
                                                                   : "Como entrar"
                                onClicked: {
                                    root.acted()
                                    root.loginShown = accountRow.modelData.id
                                    if (root.loginKind === "command")
                                        Setup.login(accountRow.modelData.id)
                                }
                            }
                            IconButton {
                                iconName: "edit"
                                tip: qsTr("Renomear")
                                onClicked: renameDialog.ask(accountRow.modelData)
                            }
                            IconButton {
                                iconName: "refresh"
                                tip: qsTr("Verificar o login e o uso")
                                onClicked: root.verify()
                            }
                            IconButton {
                                Layout.rightMargin: 4
                                iconName: "trash"
                                tip: qsTr("Apagar a conta")
                                onClicked: confirmRemove.ask(accountRow.modelData)
                            }
                        }
                    }

                    // Login pelo zabot: o endereço, o código e a saída.
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: Theme.pad
                        visible: root.loginShown === accountRow.modelData.id && root.loginKind === "command"
                        spacing: 6
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            color: accountRow.login.error ? Theme.danger : accountRow.login.ok ? Theme.success : Theme.muted
                            font.pixelSize: Theme.fontSmall
                            text: accountRow.login.active ? (accountRow.login.url ? "Abra o endereço abaixo e conclua o login no navegador. O zabot espera até 10 minutos."
                                                                                  : "Abrindo o login do provedor…")
                                : accountRow.login.ok ? "Conta conectada."
                                : (accountRow.login.error || "")
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            visible: (accountRow.login.url || "") !== "" && accountRow.login.active
                            spacing: Theme.gap
                            Text {
                                Layout.fillWidth: true
                                text: accountRow.login.url || ""
                                textFormat: Text.PlainText
                                color: Theme.secondary
                                font.family: Theme.mono
                                font.pixelSize: Theme.fontSmall
                                elide: Text.ElideRight
                            }
                            IconButton {
                                iconName: "external"
                                tip: qsTr("Abrir no navegador")
                                onClicked: Actions.openWeb(accountRow.login.url)
                            }
                            IconButton {
                                iconName: "copy"
                                tip: qsTr("Copiar o endereço")
                                onClicked: Actions.copy(accountRow.login.url)
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            visible: accountRow.login.active === true
                            spacing: Theme.gap
                            AppTextField {
                                id: codeField
                                Layout.fillWidth: true
                                implicitHeight: 34
                                font.pixelSize: Theme.fontBody
                                placeholderText: qsTr("Se o provedor mostrar um código, cole aqui")
                                onAccepted: sendCode.clicked()
                            }
                            AppButton {
                                id: sendCode
                                implicitHeight: 34
                                text: qsTr("Enviar")
                                enabled: codeField.text.trim() !== ""
                                onClicked: {
                                    Setup.sendLoginCode(accountRow.modelData.id, codeField.text)
                                    codeField.text = ""
                                }
                            }
                            AppButton {
                                kind: "ghost"
                                implicitHeight: 34
                                text: qsTr("Cancelar")
                                onClicked: Setup.cancelLogin(accountRow.modelData.id)
                            }
                        }
                    }

                    // Login pelo programa interativo: o comando já com a pasta da conta.
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: Theme.pad
                        visible: root.loginShown === accountRow.modelData.id && root.loginKind === "terminal"
                        spacing: 6
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            color: Theme.muted
                            font.pixelSize: Theme.fontSmall
                            text: qsTr("Este provedor só entra na conta pelo programa interativo. Rode o comando abaixo num terminal, escolha o login com o /auth, saia do programa e clique em Verificar.")
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.gap
                            Text {
                                Layout.fillWidth: true
                                text: root.loginShown === accountRow.modelData.id ? Setup.loginCommand(accountRow.modelData.id) : ""
                                textFormat: Text.PlainText
                                color: Theme.secondary
                                font.family: Theme.mono
                                font.pixelSize: Theme.fontSmall
                                wrapMode: Text.WrapAnywhere
                            }
                            IconButton {
                                iconName: "copy"
                                tip: qsTr("Copiar o comando")
                                onClicked: Actions.copy(Setup.loginCommand(accountRow.modelData.id))
                            }
                            IconButton {
                                iconName: "terminal"
                                tip: qsTr("Abrir um terminal na pasta da conta")
                                onClicked: Actions.openTerminal(Setup.accountDir(accountRow.modelData.id))
                            }
                            AppButton {
                                kind: "ghost"
                                implicitHeight: 30
                                iconName: "refresh"
                                text: qsTr("Verificar")
                                onClicked: root.verify()
                            }
                        }
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                visible: root.supported && root.isolated.length > 0 && root.shown.length === 0
                textFormat: Text.PlainText
                text: qsTr("Nenhuma conta encontrada.")
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
            }

            // Consulta de uso do provedor (DEC-226): ligada, o zabot lê o uso no endereço oficial.
            Rectangle {
                Layout.fillWidth: true
                Layout.topMargin: 2
                visible: root.hasUsage && root.supported
                implicitHeight: 1
                color: Theme.border
            }
            RowLayout {
                Layout.fillWidth: true
                visible: root.hasUsage
                spacing: 6
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Consulta de uso do %1").arg(root.name)
                    color: root.usageProvider.official ? Theme.text : Theme.muted
                    font.pixelSize: Theme.fontBody
                    font.weight: Font.Medium
                }
                Rectangle {
                    id: infoMark
                    implicitWidth: 16
                    implicitHeight: 16
                    radius: 8
                    color: "transparent"
                    border.width: 1
                    border.color: infoHover.hovered ? Theme.secondary : Theme.faint
                    Accessible.role: Accessible.StaticText
                    Accessible.name: infoTip.text
                    Text {
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        text: "i"
                        color: infoHover.hovered ? Theme.secondary : Theme.faint
                        font.pixelSize: Theme.fontMicro
                        font.weight: Font.Bold
                    }
                    HoverHandler {
                        id: infoHover
                    }
                    ToolTip {
                        id: infoTip
                        visible: infoHover.hovered
                        delay: 300
                        text: root.usageProvider.official
                              ? qsTr("O zabot consulta o uso no endereço oficial do %1 com a conta configurada. O login fica só neste computador; o zabot não o grava nem o envia a outro lugar.").arg(root.name)
                              : qsTr("O %1 não oferece uma consulta de uso confiável; o zabot mostra “Uso indisponível” em vez de estimar.").arg(root.name)
                    }
                }
                Item {
                    Layout.fillWidth: true
                }
                AppSwitch {
                    checkable: false
                    checked: root.usageOn && root.usageProvider.official === true
                    enabled: root.usageProvider.official === true
                    Accessible.name: qsTr("Consulta de uso do %1").arg(root.name)
                    onClicked: Usage.setEnabled(root.agent, !root.usageOn)
                }
            }
        }
    }

    ConfirmDialog {
        id: confirmRemove
        heading: qsTr("Apagar a conta?")
        message: qsTr("O login e as configurações dessa conta neste computador serão apagados. Os agentes que a usam voltam a pedir uma conta.")
        confirmText: qsTr("Apagar")
        destructive: true
        onConfirmed: payload => {
            root.acted()
            Setup.removeAccount(payload.id)
        }
    }

    // Renomear (DEC-227).
    Popup {
        id: renameDialog
        property var payload: ({})
        function ask(account) {
            payload = account
            renameField.text = account.label
            open()
        }
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(420, parent ? parent.width - 48 : 420)
        modal: true
        focus: true
        padding: Theme.padLarge
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onOpened: {
            renameField.forceActiveFocus()
            renameField.selectAll()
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
        contentItem: ColumnLayout {
            spacing: Theme.pad
            Text {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: qsTr("Renomear a conta")
                color: Theme.text
                font.pixelSize: Theme.fontHeading
                font.weight: Font.DemiBold
            }
            AppTextField {
                id: renameField
                Layout.fillWidth: true
                maximumLength: 60
                font.pixelSize: Theme.fontBody
                onAccepted: renameButton.clicked()
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.gap
                Item {
                    Layout.fillWidth: true
                }
                AppButton {
                    kind: "ghost"
                    text: qsTr("Cancelar")
                    onClicked: renameDialog.close()
                }
                AppButton {
                    id: renameButton
                    kind: "primary"
                    text: qsTr("Salvar")
                    enabled: renameField.text.trim() !== "" && renameField.text.trim() !== renameDialog.payload.label
                    onClicked: {
                        root.acted()
                        Setup.renameAccount(renameDialog.payload.id, renameField.text)
                        renameDialog.close()
                    }
                }
            }
        }
    }
}
