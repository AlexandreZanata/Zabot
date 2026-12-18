import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot
import "RoutineLabels.js" as Labels

// O formulário de uma rotina (nome, agente, agenda, instrução, o que fazer nos casos de borda) e o
// histórico das execuções. `load(dados)` preenche; salvar chama `Routines.save`. Dentro do painel
// de um agente a rotina já tem dono (`showBot: false`) e o desenho é estreito (`compact`).
Item {
    id: root
    property bool creating: false
    property string bot: ""
    property string routineId: ""
    property var bots: []
    // Mostra a escolha do agente (rotina nova) ou o atalho para a conversa dele.
    property bool showBot: true
    // Uma coluna só, com as margens do painel lateral.
    property bool compact: false
    readonly property int side: compact ? Theme.pad : 32
    signal botPicked(string id)
    signal openBot(string id)

    // O que está na tela, ainda não gravado.
    property string title: ""
    property string instruction: ""
    property bool routineEnabled: true
    property string type: "daily"
    property string time: "09:00"
    property var days: [1]
    property int day: 1
    property int minutes: 60
    property string at: ""
    property string expr: ""
    property string missed: "run_once"
    property int graceMinutes: 60
    property string overlap: "skip"
    property string onLimit: "skip"
    property int events: 0
    property bool dirty: false
    property bool advanced: false

    readonly property var history: {
        Routines.revision
        return creating || routineId === "" ? [] : Routines.runs(bot, routineId)
    }
    readonly property var live: {
        Routines.revision
        return creating || routineId === "" ? ({}) : Routines.routine(bot, routineId)
    }

    function load(data) {
        const s = data.schedule || {}
        title = data.title || data.name || ""
        instruction = data.instruction || ""
        routineEnabled = data.enabled === undefined ? true : data.enabled
        type = s.type || "manual"
        time = s.time || "09:00"
        days = s.days || [1]
        day = s.day || 1
        minutes = s.minutes || 60
        at = (s.at || "").replace("T", " ")
        expr = s.expr || ""
        missed = data.missed || "run_once"
        graceMinutes = data.graceMinutes || 60
        overlap = data.overlap || "skip"
        onLimit = data.onLimit || "skip"
        events = data.events || 0
        nameField.text = title
        instructionField.text = instruction
        dirty = false
    }

    function form() {
        return {
            id: routineId,
            title: nameField.text,
            instruction: instructionField.text,
            enabled: routineEnabled,
            schedule: { type: type, time: time, days: days, day: day, minutes: minutes, at: at.trim().replace(" ", "T"), expr: expr },
            missed: missed,
            graceMinutes: graceMinutes,
            overlap: overlap,
            onLimit: onLimit
        }
    }

    function toggleDay(d) {
        const next = days.filter(x => x !== d)
        if (next.length === days.length)
            next.push(d)
        days = next
        dirty = true
    }

    ConfirmDialog {
        id: removeDialog
        heading: qsTr("Excluir a rotina?")
        message: qsTr("Ela deixa de rodar. O histórico das execuções continua guardado.")
        confirmText: qsTr("Excluir")
        destructive: true
        onConfirmed: Routines.remove(root.bot, root.routineId)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Flickable {
            id: scroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: width
            contentHeight: column.implicitHeight + column.y + root.side
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            ColumnLayout {
                id: column
                x: root.compact ? root.side : Math.max(root.side, (scroll.width - width) / 2)
                y: root.compact ? root.side : 28
                width: root.compact ? scroll.width - 2 * root.side : Math.min(760, scroll.width - 2 * root.side)
                spacing: 6

                // Cabeçalho: estado e ações (as ações descem para a linha de baixo no painel).
                GridLayout {
                    Layout.fillWidth: true
                    columns: root.compact ? 1 : 2
                    columnSpacing: Theme.pad
                    rowSpacing: Theme.gap
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Text {
                            Layout.fillWidth: true
                            text: root.creating ? "Nova rotina" : (root.title || "Rotina")
                            textFormat: Text.PlainText
                            color: Theme.text
                            font.pixelSize: root.compact ? Theme.fontHeading : 22
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            visible: !root.creating
                            text: !root.routineEnabled ? "Desligada"
                                : (root.live.next || "") !== "" ? "Próxima execução: " + root.live.next
                                : root.type === "manual" ? "Roda quando você pedir" : "Sem próxima execução marcada"
                            color: Theme.muted
                            font.pixelSize: Theme.fontBody
                            elide: Text.ElideRight
                        }
                    }
                    RowLayout {
                        visible: !root.creating
                        Layout.fillWidth: root.compact
                        spacing: Theme.pad
                        Text {
                            textFormat: Text.PlainText
                            text: qsTr("Ativa")
                            color: Theme.muted
                            font.pixelSize: Theme.fontBody
                        }
                        Switch {
                            checked: root.routineEnabled
                            Accessible.name: qsTr("Rotina ativa")
                            onToggled: {
                                root.routineEnabled = checked
                                Routines.setEnabled(root.bot, root.routineId, checked)
                            }
                        }
                        Item {
                            visible: root.compact
                            Layout.fillWidth: true
                        }
                        AppButton {
                            text: root.live.running ? "Rodando…" : "Rodar agora"
                            iconName: "send"
                            enabled: Routines.live && !root.live.running && !root.dirty
                            ToolTip.visible: hovered && root.dirty
                            ToolTip.text: qsTr("Salve antes de rodar")
                            onClicked: Routines.runNow(root.bot, root.routineId)
                        }
                        IconButton {
                            iconName: "trash"
                            tip: qsTr("Excluir rotina")
                            onClicked: removeDialog.ask(null)
                        }
                    }
                }

                SectionLabel {
                    Layout.topMargin: Theme.padLarge
                    text: qsTr("Nome")
                }
                AppTextField {
                    id: nameField
                    Layout.fillWidth: true
                    maximumLength: 100
                    placeholderText: qsTr("Ex.: Resumo da manhã")
                    onTextEdited: root.dirty = true
                }

                SectionLabel {
                    visible: root.showBot
                    Layout.topMargin: Theme.pad
                    text: qsTr("Agente")
                }
                AppComboBox {
                    visible: root.showBot && root.creating
                    Layout.fillWidth: true
                    items: root.bots
                    current: root.bot
                    onPicked: id => root.botPicked(id)
                }
                AbstractButton {
                    id: botLink
                    visible: root.showBot && !root.creating
                    Layout.fillWidth: true
                    implicitHeight: 44
                    hoverEnabled: true
                    onClicked: root.openBot(root.bot)
                    background: Rectangle {
                        radius: Theme.radius
                        color: botLink.hovered ? Theme.raised : Theme.surface
                        border.width: 1
                        border.color: Theme.border
                    }
                    contentItem: RowLayout {
                        spacing: Theme.pad
                        Avatar {
                            Layout.leftMargin: 10
                            size: 26
                            icon: root.live.botIcon || "flabot"
                            color: root.live.botColor || ""
                        }
                        Text {
                            Layout.fillWidth: true
                            text: root.live.botName || ""
                            textFormat: Text.PlainText
                            color: Theme.text
                            font.pixelSize: Theme.fontChat
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.rightMargin: 12
                            text: qsTr("Abrir conversa")
                            color: Theme.muted
                            font.pixelSize: Theme.fontSmall
                        }
                    }
                }

                SectionLabel {
                    Layout.topMargin: Theme.pad
                    text: qsTr("Quando roda")
                }
                // Os campos da agenda quebram de linha quando o espaço é estreito.
                Flow {
                    id: when
                    Layout.fillWidth: true
                    spacing: Theme.gap
                    AppComboBox {
                        id: typeBox
                        width: root.compact ? when.width : Math.min(240, when.width)
                        items: Labels.scheduleTypes
                        current: root.type
                        onPicked: id => {
                            root.type = id
                            root.dirty = true
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        visible: timeField.visible
                        height: timeField.height
                        verticalAlignment: Text.AlignVCenter
                        text: qsTr("às")
                        color: Theme.muted
                        font.pixelSize: Theme.fontBody
                    }
                    AppTextField {
                        id: timeField
                        visible: ["daily", "weekdays", "weekly", "monthly"].indexOf(root.type) >= 0
                        width: 90
                        text: root.time
                        placeholderText: qsTr("HH:MM")
                        inputMask: "99:99"
                        onTextEdited: {
                            root.time = text
                            root.dirty = true
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        visible: root.type === "monthly"
                        height: dayBox.height
                        verticalAlignment: Text.AlignVCenter
                        text: qsTr("no dia")
                        color: Theme.muted
                        font.pixelSize: Theme.fontBody
                    }
                    SpinBox {
                        id: dayBox
                        visible: root.type === "monthly"
                        from: 1
                        to: 31
                        value: root.day
                        editable: true
                        onValueModified: {
                            root.day = value
                            root.dirty = true
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        visible: root.type === "interval"
                        height: minutesBox.height
                        verticalAlignment: Text.AlignVCenter
                        text: qsTr("a cada")
                        color: Theme.muted
                        font.pixelSize: Theme.fontBody
                    }
                    SpinBox {
                        id: minutesBox
                        visible: root.type === "interval"
                        from: 1
                        to: 10080
                        value: root.minutes
                        editable: true
                        onValueModified: {
                            root.minutes = value
                            root.dirty = true
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        visible: root.type === "interval"
                        height: minutesBox.height
                        verticalAlignment: Text.AlignVCenter
                        text: qsTr("minutos")
                        color: Theme.muted
                        font.pixelSize: Theme.fontBody
                    }
                    AppTextField {
                        visible: root.type === "once"
                        width: Math.min(220, when.width)
                        text: root.at
                        placeholderText: qsTr("AAAA-MM-DD HH:MM")
                        onTextEdited: {
                            root.at = text
                            root.dirty = true
                        }
                    }
                    AppTextField {
                        visible: root.type === "cron"
                        width: root.compact ? when.width : Math.max(0, when.width - typeBox.width - when.spacing)
                        text: root.expr
                        placeholderText: qsTr("minuto hora dia-do-mês mês dia-da-semana")
                        font.family: Theme.mono
                        onTextEdited: {
                            root.expr = text
                            root.dirty = true
                        }
                    }
                }
                Flow {
                    visible: root.type === "weekly"
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    spacing: 6
                    Repeater {
                        model: Labels.weekdays
                        AbstractButton {
                            id: dayButton
                            required property var modelData
                            readonly property bool on: root.days.indexOf(modelData.day) >= 0
                            implicitWidth: 52
                            implicitHeight: 34
                            hoverEnabled: true
                            onClicked: root.toggleDay(modelData.day)
                            background: Rectangle {
                                radius: height / 2
                                color: dayButton.on ? Theme.primary : dayButton.hovered ? Theme.hover : Theme.surface
                            }
                            contentItem: Text {
                                text: qsTranslate("zabot", dayButton.modelData.name)
                                color: dayButton.on ? Theme.primaryText : Theme.text
                                font.pixelSize: Theme.fontBody
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: root.events > 0
                    wrapMode: Text.Wrap
                    color: Theme.faint
                    font.pixelSize: Theme.fontSmall
                    text: "Esta rotina também dispara por evento (" + root.events + " gatilho" + (root.events > 1 ? "s" : "") + " no arquivo do agente)."
                }

                SectionLabel {
                    Layout.topMargin: Theme.pad
                    text: qsTr("O que fazer")
                }
                AppTextArea {
                    id: instructionField
                    Layout.fillWidth: true
                    Layout.preferredHeight: 180
                    placeholder: qsTr("Descreva o trabalho de cada execução, do começo ao fim. Ex.: Leia as novidades do projeto, resuma em cinco pontos e diga o que precisa de decisão.")
                    area.textFormat: TextEdit.PlainText
                    area.onTextChanged: {
                        if (area.activeFocus)
                            root.dirty = true
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Theme.faint
                    font.pixelSize: Theme.fontSmall
                    text: qsTr("O agente diz no fim se houve novidade. Sem novidade, a execução fica quieta: não avisa nem aparece na conversa.")
                }

                // Casos de borda.
                AbstractButton {
                    id: advancedToggle
                    Layout.topMargin: Theme.pad
                    hoverEnabled: true
                    onClicked: root.advanced = !root.advanced
                    contentItem: Row {
                        spacing: 6
                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            name: "chevron-right"
                            size: 14
                            color: Theme.muted
                            rotation: root.advanced ? 90 : 0
                        }
                        Text {
                            textFormat: Text.PlainText
                            text: qsTr("Quando algo sai do previsto")
                            color: advancedToggle.hovered ? Theme.text : Theme.muted
                            font.pixelSize: Theme.fontBody
                        }
                    }
                }
                GridLayout {
                    visible: root.advanced
                    Layout.fillWidth: true
                    columns: root.compact ? 1 : 2
                    columnSpacing: Theme.pad
                    rowSpacing: Theme.gap

                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("O zabot estava fechado na hora marcada")
                        color: Theme.secondary
                        font.pixelSize: Theme.fontBody
                    }
                    AppComboBox {
                        Layout.preferredWidth: 280
                        Layout.fillWidth: root.compact
                        items: Labels.missed
                        current: root.missed
                        onPicked: id => {
                            root.missed = id
                            root.dirty = true
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        visible: root.missed === "run_once"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("Só recupera se o atraso for de até (minutos)")
                        color: Theme.secondary
                        font.pixelSize: Theme.fontBody
                    }
                    SpinBox {
                        visible: root.missed === "run_once"
                        from: 1
                        to: 10080
                        value: root.graceMinutes
                        editable: true
                        onValueModified: {
                            root.graceMinutes = value
                            root.dirty = true
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("A execução anterior ainda está rodando")
                        color: Theme.secondary
                        font.pixelSize: Theme.fontBody
                    }
                    AppComboBox {
                        Layout.preferredWidth: 280
                        Layout.fillWidth: root.compact
                        items: Labels.overlap
                        current: root.overlap
                        onPicked: id => {
                            root.overlap = id
                            root.dirty = true
                        }
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("O agente bateu no limite de uso")
                        color: Theme.secondary
                        font.pixelSize: Theme.fontBody
                    }
                    AppComboBox {
                        Layout.preferredWidth: 280
                        Layout.fillWidth: root.compact
                        items: Labels.onLimit
                        current: root.onLimit
                        onPicked: id => {
                            root.onLimit = id
                            root.dirty = true
                        }
                    }
                }

                // Histórico.
                SectionLabel {
                    visible: !root.creating
                    Layout.topMargin: Theme.padLarge
                    text: qsTr("Execuções")
                }
                Text {
                    textFormat: Text.PlainText
                    visible: !root.creating && root.history.length === 0
                    text: qsTr("Ainda não rodou.")
                    color: Theme.faint
                    font.pixelSize: Theme.fontBody
                }
                Repeater {
                    model: root.history
                    Rectangle {
                        id: run
                        required property var modelData
                        /// O resultado inteiro e os números da execução (auditoria 8 item 9).
                        property bool open: false
                        Layout.fillWidth: true
                        implicitHeight: runColumn.implicitHeight + 20
                        radius: Theme.radiusSmall
                        color: Theme.surface
                        border.width: 1
                        border.color: Theme.border
                        ColumnLayout {
                            id: runColumn
                            x: 12
                            y: 10
                            width: parent.width - 24
                            spacing: 4
                            RowLayout {
                                spacing: 8
                                Chip {
                                    tone: Labels.tone(run.modelData.state)
                                    text: Labels.state(run.modelData.state)
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: run.modelData.when + "  ·  " + Labels.cause(run.modelData.cause)
                                        + (run.modelData.duration !== "" ? "  ·  " + run.modelData.duration : "")
                                    color: Theme.muted
                                    font.pixelSize: Theme.fontSmall
                                    elide: Text.ElideRight
                                }
                                AppButton {
                                    visible: run.modelData.active && Routines.live
                                    kind: "ghost"
                                    implicitHeight: 26
                                    text: qsTr("Cancelar")
                                    onClicked: Routines.cancel(run.modelData.id)
                                }
                            }
                            Text {
                                id: runText
                                Layout.fillWidth: true
                                visible: text !== ""
                                text: run.modelData.summary !== "" ? run.modelData.summary : run.modelData.reason
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                maximumLineCount: run.open ? 100000 : 4
                                elide: Text.ElideRight
                                color: Theme.secondary
                                font.pixelSize: Theme.fontBody
                            }
                            // Detalhe da execução: os números, o texto inteiro e rodar de novo.
                            Text {
                                Layout.fillWidth: true
                                visible: run.open
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                text: qsTr("Tokens: %1").arg(Number(run.modelData.tokens || 0).toLocaleString(Qt.locale(), "f", 0))
                                      + (run.modelData.reason !== "" && run.modelData.summary !== "" ? "  ·  " + run.modelData.reason : "")
                                color: Theme.muted
                                font.pixelSize: Theme.fontSmall
                            }
                            RowLayout {
                                spacing: Theme.gap
                                AppButton {
                                    kind: "ghost"
                                    implicitHeight: 26
                                    text: run.open ? qsTr("Menos") : qsTr("Detalhes")
                                    Accessible.name: run.open ? qsTr("Esconder os detalhes da execução") : qsTr("Ver os detalhes da execução")
                                    onClicked: run.open = !run.open
                                }
                                AppButton {
                                    visible: run.open && !run.modelData.active && Routines.live
                                    kind: "ghost"
                                    implicitHeight: 26
                                    text: qsTr("Rodar de novo")
                                    onClicked: Routines.runNow(root.bot, root.routineId)
                                }
                                AppButton {
                                    visible: run.open && runText.text !== ""
                                    kind: "ghost"
                                    implicitHeight: 26
                                    text: qsTr("Copiar")
                                    onClicked: Actions.copy(runText.text)
                                }
                            }
                        }
                    }
                }
            }
        }

        // Rodapé fixo: só aparece com mudança por gravar.
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 64
            visible: root.creating || root.dirty
            color: Theme.bg
            Rectangle {
                width: parent.width
                height: 1
                color: Theme.border
            }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: root.side
                anchors.rightMargin: root.side
                spacing: Theme.gap
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: root.creating ? "" : "Mudanças não salvas"
                    color: Theme.muted
                    font.pixelSize: Theme.fontBody
                    elide: Text.ElideRight
                }
                AppButton {
                    visible: !root.creating
                    kind: "ghost"
                    text: qsTr("Descartar")
                    onClicked: root.load(Routines.routine(root.bot, root.routineId))
                }
                AppButton {
                    kind: "primary"
                    text: root.creating ? "Criar rotina" : "Salvar"
                    enabled: nameField.text.trim() !== "" && instructionField.text.trim() !== "" && root.bot !== ""
                    onClicked: Routines.save(root.bot, root.form())
                }
            }
        }
    }
}
