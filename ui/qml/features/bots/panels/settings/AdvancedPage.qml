import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// Ajustes finos das rotinas do agente: ligadas ou não, o fuso da agenda e os tetos de gasto.
Item {
    id: root
    property string title: "Avançado"
    property string botId: ""
    property bool saving: false
    property int ticket: 0
    readonly property var bot: {
        Bots.revision
        return Bots.bot(botId)
    }
    readonly property bool dirty: zoneField.text.trim() !== (bot.timezone || "")
        || number(runTokens) !== Number(bot.budgetTokens || 0)
        || number(runMinutes) !== Number(bot.budgetMinutes || 0)
        || number(hourly) !== Number(bot.runsPerHour || 0)
        || number(daily) !== Number(bot.dailyTokens || 0)
        || number(failures) !== Number(bot.maxFailures || 0)

    function number(field) {
        const n = parseInt(field.text, 10)
        return isNaN(n) ? 0 : n
    }

    function load() {
        const b = Bots.bot(botId)
        zoneField.text = b.timezone || ""
        runTokens.text = String(b.budgetTokens || 0)
        runMinutes.text = String(b.budgetMinutes || 0)
        hourly.text = String(b.runsPerHour || 0)
        daily.text = String(b.dailyTokens || 0)
        failures.text = String(b.maxFailures || 0)
    }

    Component.onCompleted: load()

    Connections {
        target: Bots
        enabled: root.saving
        function onSaved(id, ticket) {
            if (ticket !== root.ticket)
                return
            root.saving = false
            root.load()
        }
        function onFailed(message, ticket) {
            if (ticket !== root.ticket)
                return
            root.saving = false
        }
    }

    // Um campo numérico do formulário, com o rótulo e a explicação.
    component Amount: ColumnLayout {
        id: amount
        property string label: ""
        property string hint: ""
        property alias text: field.text
        Layout.fillWidth: true
        Layout.leftMargin: Theme.pad
        Layout.rightMargin: Theme.pad
        spacing: 4
        SectionLabel {
            Layout.leftMargin: 2
            Layout.topMargin: 8
            text: amount.label
        }
        AppTextField {
            id: field
            Layout.fillWidth: true
            inputMethodHints: Qt.ImhDigitsOnly
            validator: RegularExpressionValidator {
                regularExpression: /[0-9]{0,12}/
            }
            Accessible.name: amount.label
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 2
            visible: amount.hint !== ""
            text: amount.hint
            color: Theme.faint
            font.pixelSize: Theme.fontSmall
            wrapMode: Text.Wrap
        }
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

            SettingCard {
                Layout.margins: Theme.pad
                Layout.bottomMargin: 0
                RowLayout {
                    Layout.fillWidth: true
                    Layout.margins: Theme.pad
                    spacing: Theme.pad
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: qsTr("Rotinas ligadas")
                            color: Theme.text
                            font.pixelSize: Theme.fontChat
                            font.weight: Font.Medium
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: qsTr("Desligado, o agente só conversa: nenhuma rotina dele dispara.")
                            color: Theme.muted
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.Wrap
                        }
                    }
                    Switch {
                        checked: root.bot.status !== "disabled"
                        Accessible.name: qsTr("Rotinas ligadas")
                        onToggled: Bots.setEnabled(root.botId, checked)
                    }
                }
                SettingDivider {
                    visible: root.bot.status === "paused"
                }
                RowLayout {
                    visible: root.bot.status === "paused"
                    Layout.fillWidth: true
                    Layout.margins: Theme.pad
                    spacing: Theme.pad
                    Text {
                        Layout.fillWidth: true
                        text: "Em pausa" + ((root.bot.reason || "") !== "" ? ": " + root.bot.reason : "")
                        textFormat: Text.PlainText
                        color: Theme.warning
                        font.pixelSize: Theme.fontBody
                        wrapMode: Text.Wrap
                    }
                    AppButton {
                        text: qsTr("Retomar")
                        onClicked: Bots.resume(root.botId)
                    }
                }
            }

            SectionLabel {
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: Theme.pad
                text: qsTr("Fuso da agenda")
            }
            AppTextField {
                id: zoneField
                Layout.fillWidth: true
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                placeholderText: Bots.systemZone()
                Accessible.name: qsTr("Fuso da agenda")
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: Theme.pad + 2
                Layout.rightMargin: Theme.pad
                spacing: Theme.gap
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("“Todo dia às 9h” é 9h neste fuso.")
                    color: Theme.faint
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.Wrap
                }
                AppButton {
                    visible: zoneField.text.trim() !== Bots.systemZone()
                    text: qsTr("Usar o deste computador")
                    kind: "ghost"
                    onClicked: zoneField.text = Bots.systemZone()
                }
            }

            SectionLabel {
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: Theme.padLarge
                text: qsTr("Tetos de cada execução")
            }
            Amount {
                id: runTokens
                label: qsTr("Tokens por execução")
                hint: qsTr("A execução é interrompida ao passar disto.")
            }
            Amount {
                id: runMinutes
                label: qsTr("Minutos por execução")
            }

            SectionLabel {
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: Theme.padLarge
                text: qsTr("Tetos do agente")
            }
            Amount {
                id: hourly
                label: qsTr("Execuções por hora")
            }
            Amount {
                id: daily
                label: qsTr("Tokens por dia")
                hint: qsTr("Soma das rotinas no dia, no fuso da agenda. As conversas não entram.")
            }
            Amount {
                id: failures
                label: qsTr("Falhas seguidas até pausar")
            }
            Item {
                Layout.preferredHeight: Theme.pad
            }
        }
    }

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
                enabled: root.dirty && !root.saving && zoneField.text.trim() !== ""
                onClicked: {
                    root.saving = true
                    root.ticket = Bots.patch(root.botId, {
                        timezone: zoneField.text.trim(),
                        budgetTokens: root.number(runTokens),
                        budgetMinutes: root.number(runMinutes),
                        runsPerHour: root.number(hourly),
                        dailyTokens: root.number(daily),
                        maxFailures: root.number(failures)
                    })
                }
            }
        }
    }
}
