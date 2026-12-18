import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Zabot

// O que as rotinas do agente podem fazer sem o dono por perto: o que acontece com um pedido de
// aprovação e as regras fixas gravadas na definição dele.
Item {
    id: root
    property string title: "Permissões"
    property string botId: ""
    readonly property var bot: {
        Bots.revision
        return Bots.bot(botId)
    }
    readonly property var rules: bot.permissions || []
    readonly property int minutesPerHour: 60

    function actionLabel(action) {
        switch (action) {
        case "fs.read":
            return "Ler arquivos"
        case "fs.write":
            return "Gravar arquivos"
        case "terminal.run":
            return "Rodar comandos"
        case "delegate":
            return "Delegar a outro agente"
        case "tool.call":
            return "Usar ferramenta"
        }
        return action
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: Theme.gap

            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.margins: Theme.pad
                Layout.bottomMargin: 0
                wrapMode: Text.Wrap
                color: Theme.muted
                font.pixelSize: Theme.fontSmall
                text: qsTr("Valem para as rotinas deste agente, que rodam sem você por perto. Na conversa, ele pergunta na hora, como sempre.")
            }

            SectionLabel {
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: Theme.gap
                text: qsTr("Quando a rotina pede aprovação")
            }
            SettingCard {
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                ChoiceRow {
                    Layout.fillWidth: true
                    label: qsTr("Perguntar e esperar")
                    hint: qsTr("A execução fica parada até você responder ou o prazo vencer.")
                    chosen: root.bot.approvalsMode === "ask"
                    onClicked: Bots.patch(root.botId, { approvalsMode: "ask" })
                }
                SettingDivider {}
                ChoiceRow {
                    Layout.fillWidth: true
                    label: qsTr("Negar na hora")
                    hint: qsTr("O que não estiver permitido nas regras é recusado sem perguntar.")
                    chosen: root.bot.approvalsMode === "deny"
                    onClicked: Bots.patch(root.botId, { approvalsMode: "deny" })
                }
                SettingDivider {
                    visible: root.bot.approvalsMode === "ask"
                }
                RowLayout {
                    visible: root.bot.approvalsMode === "ask"
                    Layout.fillWidth: true
                    Layout.margins: Theme.pad
                    spacing: Theme.pad
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: qsTr("Prazo da pergunta, em horas")
                        color: Theme.text
                        font.pixelSize: Theme.fontChat
                        font.weight: Font.Medium
                        wrapMode: Text.Wrap
                    }
                    SpinBox {
                        id: hours
                        from: 1
                        to: 168
                        editable: true
                        value: Math.max(1, Math.round((root.bot.approvalsTtl || 0) / root.minutesPerHour))
                        Accessible.name: qsTr("Prazo da pergunta, em horas")
                        onValueModified: Bots.patch(root.botId, { approvalsTtl: value * root.minutesPerHour })
                    }
                }
            }

            SectionLabel {
                Layout.leftMargin: Theme.pad + 2
                Layout.topMargin: Theme.pad
                text: qsTr("Regras fixas")
            }
            Text {
                textFormat: Text.PlainText
                visible: root.rules.length === 0
                Layout.fillWidth: true
                Layout.leftMargin: Theme.pad + 2
                Layout.rightMargin: Theme.pad
                wrapMode: Text.Wrap
                text: qsTr("Nenhuma regra fixa: tudo o que precisa de aprovação segue a escolha acima.")
                color: Theme.faint
                font.pixelSize: Theme.fontBody
            }
            SettingCard {
                visible: root.rules.length > 0
                Layout.leftMargin: Theme.pad
                Layout.rightMargin: Theme.pad
                Repeater {
                    model: root.rules
                    ColumnLayout {
                        id: rule
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        spacing: 0
                        SettingDivider {
                            visible: rule.index > 0
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.margins: Theme.pad
                            spacing: Theme.pad
                            Chip {
                                tone: rule.modelData.allow ? "good" : "bad"
                                text: rule.modelData.allow ? "Permite" : "Nega"
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                Text {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: root.actionLabel(rule.modelData.action)
                                    color: Theme.text
                                    font.pixelSize: Theme.fontChat
                                    font.weight: Font.Medium
                                    elide: Text.ElideRight
                                }
                                Text {
                                    Layout.fillWidth: true
                                    visible: text !== ""
                                    text: rule.modelData.target
                                    textFormat: Text.PlainText
                                    color: Theme.muted
                                    font.pixelSize: Theme.fontSmall
                                    wrapMode: Text.WrapAnywhere
                                }
                            }
                        }
                    }
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.margins: Theme.pad
                wrapMode: Text.Wrap
                color: Theme.faint
                font.pixelSize: Theme.fontSmall
                text: qsTr("As regras fixas vêm da definição do agente (o arquivo exportado ou importado) e ainda não são editadas por aqui.")
            }
        }
    }
}
