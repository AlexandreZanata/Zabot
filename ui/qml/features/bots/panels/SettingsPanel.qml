import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Configurações do agente aberto: quem ele é (perfil), com o que pensa ("Cérebro"), o que sabe
// ("Sabe"), o que faz sozinho ("Faz"), o que pode ("Regras") e como avisa ("Me notificar").
// O perfil, o modelo e a cor do chat gravam pelo botão Salvar; as páginas de dentro gravam na hora.
Item {
    id: root
    property string title: ""
    property var bot: ({})
    readonly property string botId: bot.botId || ""
    property bool saving: false
    property int ticket: 0
    property bool editingLook: false

    // Formulário do perfil.
    property string color: ""
    property string icon: "flabot"
    property string agent: ""
    property string model: ""
    property string effort: ""
    // Conta do agente (DEC-114): vazia segue a padrão do provedor.
    property string account: ""
    property string chatColor: ""
    // Tamanho da pasta de trabalho; relido ao abrir e ao voltar de uma página de dentro.
    property string filesSize: ""

    readonly property var stored: {
        Bots.revision
        return Bots.bot(botId)
    }
    readonly property bool dirty: nameField.text !== (stored.name || "")
        || titleField.text !== (stored.title || "")
        || aboutField.text !== (stored.instruction || "")
        || color !== (stored.color || "") || icon !== (stored.icon || "flabot")
        || agent !== (stored.agent || "") || model !== (stored.model || "")
        || effort !== (stored.effort || "") || chatColor !== (stored.chatColor || "")
        || account !== (stored.account || "")
    readonly property int noteCount: {
        Knowledge.revision
        return Knowledge.notes(botId).length
    }
    readonly property bool hasInstructions: {
        Knowledge.revision
        return Knowledge.instructions(botId).trim() !== ""
    }
    readonly property int routineCount: {
        Routines.revision
        Bots.revision
        return Routines.forBot(botId).length
    }
    readonly property var usage: {
        Routines.revision
        Bots.revision
        return Routines.usage(botId)
    }

    function load() {
        const b = Bots.bot(botId)
        nameField.text = b.name || ""
        titleField.text = b.title || ""
        aboutField.text = b.instruction || ""
        color = b.color || ""
        icon = b.icon || "flabot"
        agent = b.agent || ""
        model = b.model || ""
        effort = b.effort || ""
        account = b.account || ""
        chatColor = b.chatColor || ""
        filesSize = ""
        measure()
    }

    // A contagem roda fora da thread da janela (DEC-84); o resultado chega por `workdirMeasured`.
    function measure() {
        if (botId !== "")
            Bots.measureWorkdir(botId)
        else
            filesSize = ""
    }

    function open(page, props) {
        StackView.view.push(page, Object.assign({ botId: botId }, props || {}))
    }
    /// Vai direto às rotinas do agente (da área Atividade, auditoria 8 itens 7 e 9).
    function openRoutines() {
        open(routinesPage)
    }

    // "Nenhuma", "1 salva", "3 salvas": a contagem que resume uma linha.
    function tally(n, none, one, many) {
        return n === 0 ? none : n === 1 ? "1 " + one : n + " " + many
    }

    Component.onCompleted: load()
    onBotIdChanged: load()
    StackView.onActivated: measure()

    Connections {
        target: Bots
        function onWorkdirMeasured(id, size) {
            if (id === root.botId)
                root.filesSize = size
        }
    }

    Connections {
        target: Bots
        enabled: root.saving
        function onSaved(id, ticket) {
            if (ticket !== root.ticket)
                return
            root.saving = false
        }
        function onFailed(message, ticket) {
            if (ticket !== root.ticket)
                return
            root.saving = false
        }
    }

    Component {
        id: instructionsPage
        InstructionsPage {}
    }
    Component {
        id: memoriesPage
        MemoriesPage {}
    }
    Component {
        id: skillsPage
        SkillsPage {}
    }
    Component {
        id: fallbackPage
        FallbackPage {}
    }
    Component {
        id: filesPage
        FilesPanel {}
    }
    Component {
        id: routinesPage
        BotRoutinesPage {}
    }
    Component {
        id: usagePage
        UsagePage {}
    }
    Component {
        id: appsPage
        AppsPage {}
    }
    Component {
        id: exportPage
        ExportPage {}
    }
    Component {
        id: permissionsPage
        PermissionsPage {}
    }
    Component {
        id: advancedPage
        AdvancedPage {}
    }
    Component {
        id: notifyPage
        NotifyPage {}
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        anchors.bottomMargin: footer.height
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: 6

            // --- Perfil ---------------------------------------------------------------------
            AbstractButton {
                id: look
                Layout.alignment: Qt.AlignHCenter
                Layout.topMargin: Theme.padLarge
                implicitWidth: 76
                implicitHeight: 76
                hoverEnabled: true
                Accessible.name: qsTr("Trocar aparência")
                ToolTip.visible: hovered
                ToolTip.delay: 400
                ToolTip.text: root.editingLook ? "Fechar aparência" : "Trocar cor e ícone"
                onClicked: root.editingLook = !root.editingLook
                contentItem: Avatar {
                    size: 72
                    icon: root.icon
                    color: root.color
                    blinking: true
                }
                background: Rectangle {
                    radius: width / 2
                    color: "transparent"
                    border.width: look.hovered || root.editingLook ? 2 : 0
                    border.color: Theme.borderStrong
                }
                // O lápis diz que o avatar é editável.
                Rectangle {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    width: 24
                    height: 24
                    radius: width / 2
                    color: Theme.surface
                    border.width: 1
                    border.color: Theme.borderStrong
                    Icon {
                        anchors.centerIn: parent
                        name: "edit"
                        size: 12
                        color: Theme.muted
                    }
                }
            }
            ColumnLayout {
                visible: root.editingLook
                Layout.fillWidth: true
                Layout.margins: Theme.pad
                spacing: 14
                ColorPicker {
                    Layout.alignment: Qt.AlignHCenter
                    value: root.color
                    swatch: 16
                    columnSpacing: 12
                    rowSpacing: 12
                    onPicked: color => root.color = color
                }
                IconPicker {
                    Layout.alignment: Qt.AlignHCenter
                    value: root.icon
                    color: root.color
                    onPicked: icon => root.icon = icon
                }
            }

            SectionLabel {
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: Theme.pad
                text: qsTr("Nome")
            }
            AppTextField {
                id: nameField
                Layout.fillWidth: true
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                maximumLength: 60
            }
            SectionLabel {
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: 8
                text: qsTr("Título")
            }
            AppTextField {
                id: titleField
                Layout.fillWidth: true
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                maximumLength: 120
                placeholderText: qsTr("Ex.: Revisor de contratos")
            }
            SectionLabel {
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: 8
                text: qsTr("Descrição")
            }
            AppTextArea {
                id: aboutField
                Layout.fillWidth: true
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                placeholder: qsTr("Em que este agente deve ajudar?")
            }

            // --- Cérebro --------------------------------------------------------------------
            SectionLabel {
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: Theme.padLarge
                text: qsTr("Cérebro")
            }
            SettingCard {
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                Item {
                    id: modelRow
                    Layout.fillWidth: true
                    implicitHeight: 52
                    Icon {
                        id: modelIcon
                        anchors.left: parent.left
                        anchors.leftMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        name: "spark"
                        size: 18
                        color: Theme.muted
                    }
                    Text {
                        textFormat: Text.PlainText
                        id: modelLabel
                        anchors.left: modelIcon.right
                        anchors.leftMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Modelo")
                        color: Theme.text
                        font.pixelSize: Theme.fontChat
                        font.weight: Font.Medium
                    }
                    ModelButton {
                        anchors.right: parent.right
                        anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        // Nunca passa por cima do rótulo num painel estreito.
                        width: Math.min(implicitWidth, modelRow.width - modelLabel.x - modelLabel.width - 12)
                        agent: root.agent
                        model: root.model
                        effort: root.effort
                        onPicked: (agent, model, effort) => {
                            // A conta é de um provedor: trocar de agente volta à padrão dele.
                            if (agent !== root.agent)
                                root.account = ""
                            root.agent = agent
                            root.model = model
                            root.effort = effort
                        }
                    }
                }
                SettingDivider {
                    visible: accountRow.visible
                }
                Item {
                    id: accountRow
                    Layout.fillWidth: true
                    implicitHeight: 52
                    visible: Setup.available && root.agent !== "" && Setup.accountsSupported(root.agent)
                    property int rev: 0
                    readonly property var choices: {
                        rev
                        const list = Setup.accounts(root.agent)
                        const out = []
                        for (let i = 0; i < list.length; ++i)
                            out.push({ id: list[i].id, name: list[i].label })
                        return out
                    }
                    Connections {
                        target: Setup
                        function onAccountsChanged(agent) {
                            if (agent === root.agent)
                                accountRow.rev++
                        }
                    }
                    Icon {
                        id: accountIcon
                        anchors.left: parent.left
                        anchors.leftMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        name: "shield"
                        size: 18
                        color: Theme.muted
                    }
                    Text {
                        textFormat: Text.PlainText
                        id: accountLabel
                        anchors.left: accountIcon.right
                        anchors.leftMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Conta")
                        color: Theme.text
                        font.pixelSize: Theme.fontChat
                        font.weight: Font.Medium
                    }
                    AppComboBox {
                        anchors.right: parent.right
                        anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(260, accountRow.width - accountLabel.x - accountLabel.width - 12)
                        items: accountRow.choices
                        emptyText: {
                            accountRow.rev
                            return "Padrão (" + Setup.accountLabel(Setup.defaultAccount(root.agent)) + ")"
                        }
                        current: root.account
                        onPicked: id => root.account = id
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: qsTr("Vale para as conversas e rotinas novas deste agente")
                    }
                }
                SettingDivider {}
                SettingRow {
                    Layout.fillWidth: true
                    iconName: "swap"
                    label: qsTr("Modelos de reserva")
                    value: root.tally((root.stored.fallback || []).length, "Nenhum", "modelo", "modelos")
                    onClicked: root.open(fallbackPage)
                }
                SettingDivider {}
                Item {
                    Layout.fillWidth: true
                    implicitHeight: 52
                    Icon {
                        id: chatIcon
                        anchors.left: parent.left
                        anchors.leftMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        name: "palette"
                        size: 18
                        color: Theme.muted
                    }
                    Text {
                        textFormat: Text.PlainText
                        anchors.left: chatIcon.right
                        anchors.leftMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Cor do chat")
                        color: Theme.text
                        font.pixelSize: Theme.fontChat
                        font.weight: Font.Medium
                    }
                    Row {
                        anchors.right: parent.right
                        anchors.rightMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        Repeater {
                            model: Theme.chatColors
                            Rectangle {
                                id: swatch
                                required property string modelData
                                readonly property bool chosen: root.chatColor === modelData
                                width: 20
                                height: 20
                                radius: 10
                                color: modelData === "" ? Theme.surface : modelData
                                border.width: chosen ? 2 : 1
                                border.color: chosen ? Theme.text : Theme.borderStrong
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: modelData === "" ? "Cor padrão" : "Cor " + modelData
                                MouseArea {
                                    anchors.fill: parent
                                    anchors.margins: -3
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.chatColor = swatch.modelData
                                }
                            }
                        }
                    }
                }
            }

            // --- Sabe -----------------------------------------------------------------------
            SectionLabel {
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: Theme.padLarge
                text: qsTr("Sabe")
            }
            SettingCard {
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                SettingRow {
                    Layout.fillWidth: true
                    iconName: "file"
                    label: qsTr("Instruções")
                    value: root.hasInstructions ? "Definidas" : "Vazio"
                    onClicked: root.open(instructionsPage)
                }
                SettingDivider {}
                SettingRow {
                    Layout.fillWidth: true
                    iconName: "bookmark"
                    label: qsTr("Memórias")
                    value: root.tally(root.noteCount, "Nenhuma", "salva", "salvas")
                    onClicked: root.open(memoriesPage)
                }
                SettingDivider {}
                SettingRow {
                    Layout.fillWidth: true
                    iconName: "book"
                    label: qsTr("Habilidades")
                    value: root.tally((root.stored.skills || []).length, "Nenhuma", "atribuída", "atribuídas")
                    onClicked: root.open(skillsPage)
                }
                SettingDivider {}
                SettingRow {
                    Layout.fillWidth: true
                    iconName: "folder"
                    label: qsTr("Arquivos")
                    value: root.filesSize
                    onClicked: root.open(filesPage, { title: qsTr("Arquivos") })
                }
            }

            // --- Faz ------------------------------------------------------------------------
            SectionLabel {
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: Theme.padLarge
                text: qsTr("Faz")
            }
            SettingCard {
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                SettingRow {
                    Layout.fillWidth: true
                    iconName: "clock"
                    label: qsTr("Rotinas")
                    value: root.tally(root.routineCount, "Nenhuma", "configurada", "configuradas")
                    onClicked: root.open(routinesPage)
                }
                SettingDivider {}
                SettingRow {
                    Layout.fillWidth: true
                    iconName: "gauge"
                    label: qsTr("Uso")
                    value: Number(root.usage.tokensToday || 0).toLocaleString(Qt.locale(), "f", 0) + " tokens hoje"
                    onClicked: root.open(usagePage)
                }
                SettingDivider {}
                SettingRow {
                    Layout.fillWidth: true
                    iconName: "plug"
                    label: qsTr("Apps")
                    value: root.tally((root.stored.connectors || []).length, "Nenhum", "liberado", "liberados")
                    onClicked: root.open(appsPage)
                }
                SettingDivider {}
                SettingRow {
                    Layout.fillWidth: true
                    iconName: "upload"
                    label: qsTr("Exportar agente")
                    onClicked: root.open(exportPage)
                }
            }

            // --- Regras ---------------------------------------------------------------------
            SectionLabel {
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: Theme.padLarge
                text: qsTr("Regras")
            }
            SettingCard {
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                SettingRow {
                    Layout.fillWidth: true
                    iconName: "shield"
                    label: qsTr("Permissões")
                    value: root.stored.approvalsMode === "deny" ? "Nega sem perguntar" : "Pergunta antes"
                    onClicked: root.open(permissionsPage)
                }
                SettingDivider {}
                SettingRow {
                    Layout.fillWidth: true
                    iconName: "sliders"
                    label: qsTr("Avançado")
                    value: root.stored.status === "disabled" ? "Rotinas desligadas"
                         : root.stored.status === "paused" ? "Rotinas em pausa" : ""
                    onClicked: root.open(advancedPage)
                }
            }

            // --- Me notificar ---------------------------------------------------------------
            SettingCard {
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                Layout.topMargin: Theme.padLarge
                SettingRow {
                    Layout.fillWidth: true
                    iconName: root.stored.muted ? "bell-off" : "bell"
                    label: qsTr("Me notificar")
                    value: root.stored.muted ? "Silenciado" : "Novidades"
                    onClicked: root.open(notifyPage)
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.leftMargin: Theme.pad + 2
                Layout.rightMargin: Theme.pad
                Layout.bottomMargin: Theme.padLarge
                wrapMode: Text.Wrap
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
                text: qsTr("Escolha se as respostas e os resultados das rotinas deste agente contam como novidade para você. Silenciado, ele continua trabalhando.")
            }
        }
    }

    // Rodapé fixo: o estado do formulário está sempre à vista.
    Rectangle {
        id: footer
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 58
        color: Theme.bg
        Rectangle {
            width: parent.width
            height: 1
            color: Theme.border
        }
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: Theme.pad
            anchors.rightMargin: Theme.pad
            spacing: Theme.gap
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                color: root.dirty ? Theme.warning : Theme.faint
                font.pixelSize: Theme.fontSmall
                text: root.dirty ? "Alterações não salvas" : "Tudo salvo"
            }
            AppButton {
                visible: root.dirty
                text: qsTr("Desfazer")
                kind: "ghost"
                onClicked: root.load()
            }
            AppButton {
                text: root.saving ? "Salvando..." : "Salvar"
                kind: "primary"
                enabled: root.dirty && !root.saving && nameField.text.trim() !== "" && root.agent !== ""
                onClicked: {
                    root.saving = true
                    root.ticket = Bots.save({
                        id: root.botId,
                        name: nameField.text,
                        title: titleField.text,
                        instruction: aboutField.text,
                        color: root.color,
                        icon: root.icon,
                        agent: root.agent,
                        model: root.model,
                        effort: root.effort,
                        account: root.account,
                        chatColor: root.chatColor
                    }, false)
                }
            }
        }
    }
}
